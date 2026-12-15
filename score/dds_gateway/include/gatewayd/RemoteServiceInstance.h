/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
 *
 * See the NOTICE file(s) distributed with this work for additional
 * information regarding copyright ownership.
 *
 * This program and the accompanying materials are made available under the
 * terms of the Apache License Version 2.0 which is available at
 * https://www.apache.org/licenses/LICENSE-2.0
 *
 * SPDX-License-Identifier: Apache-2.0
 ********************************************************************************/
#ifndef DDS_GATEWAY_REMOTE_SERVICE_INSTANCE_H
#define DDS_GATEWAY_REMOTE_SERVICE_INSTANCE_H
#include "score/dds_gateway/include/configparser/Config.h"
#include "score/dds_gateway/include/types/TypeRegistry.h"
#include "score/dds_gateway/include/gatewayd/serialization/DynamicSerializer.h"
#include "score/mw/com/impl/generic_skeleton.h"
#include <condition_variable>
#include <cstddef>
#include <map>
#include <memory>
#include <mutex>

namespace dds_gateway::service
{

/**
 * @brief One retained DDS-backed mw::com skeleton.
 *
 * Constructed during initialization and retained across availability changes.
 * On loss of availability, close admission, drain all admitted events and
 * withdraw the offer. On restoration, offer the retained skeleton and reopen
 * admission only after successful offering. Decode directly into LoLa SHM.
 */
class RemoteServiceInstance final
{
  public:
    using GenericSkeleton = score::mw::com::impl::GenericSkeleton;
    using SkeletonEvent = score::mw::com::impl::GenericSkeletonEvent;
    /**
     * @brief Construct a retained skeleton instance and resolve all event contexts.
     * Does not offer the skeleton or allocate intermediate native buffers.
     * @param group Configured service and events.
     * @param types Registry supplying borrowed datatype references.
     * @param serializer Borrowed CDR serializer.
     * @return Initialized instance or configuration error.
     * @pre Called during initialization; types and serializer outlive the instance.
     */
    static score::Result<std::unique_ptr<RemoteServiceInstance>>
    Create(const config::ServiceGroup &group, const dds::TypeRegistry &types,
           const dds::DynamicSerializer &serializer);
    /**
     * @brief Shut down before destroying the retained skeleton.
     * @pre No external callbacks can access this instance.
     */
    ~RemoteServiceInstance() noexcept;
    RemoteServiceInstance(const RemoteServiceInstance &) = delete;
    RemoteServiceInstance &operator=(const RemoteServiceInstance &) = delete;
    /**
     * @brief Offer the retained skeleton and open admission on success.
     * @return Success or middleware error.
     * @pre Lifecycle notifications are ordered by the manager.
     */
    score::Result<void> Offer();

    /**
     * @brief Close admission without waiting for admitted deliveries.
     * Used to close all services before draining on disconnect.
     */
    void CloseDelivery() noexcept;

    /**
     * @brief Withdraws the remote service.
     *
     * Closes delivery admission, waits for all admitted
     * deliveries to complete, and stops offering the
     * retained GenericSkeleton.
     *
     * Repeated calls are idempotent.
     *
     * @note The native StopOfferService() interface does
     * not return an error result.
     */
    void StopOffer() noexcept;

    /**
     * @brief Admit and synchronously deliver one CDR sample.
     * Resolve event, allocate LoLa slot, deserialize directly and publish.
     * @param event Configured event identifier.
     * @param cdr Borrowed bytes valid throughout the call.
     * @return Success or admission, lookup, decoding or publication error.
     */
    score::Result<void> ForwardEvent(EventId event, ByteView cdr);
    /**
     * @brief Query actual middleware offer state under delivery mutex.
     * @return True if offered; does not imply admission is open.
     */
    bool IsOffered() const noexcept;
    /**
     * @brief Permanently close admission, drain and withdraw.
     * Retained resources are destroyed with the instance.
     * @pre Caller has no active admission.
     */
    void Shutdown() noexcept;

  private:
    /**
     * @brief Drain and withdraw while holding operation_mutex_.
     * @pre Caller owns no delivery admission.
     */
    void WithdrawLocked() noexcept;

    /**
     * @brief Decode and publish a previously admitted sample directly into SHM.
     * @param event Configured event identifier.
     * @param cdr Borrowed CDR bytes.
     * @return Success or lookup, validation, allocation, decoding or send error.
     * @pre A successful DeliveryAdmission remains alive until this call returns.
     */
    score::Result<void> ForwardAdmittedEvent(EventId event, ByteView cdr);
    /**
     * @brief Immutable event routing context prepared during initialization.
     */
    struct EventContext
    {
        /// Borrowed datatype owned by the type registry.
        const dds::IDataType *type;

        /// Borrowed event owned by the retained skeleton.
        SkeletonEvent *event;

        /// Native sample size including padding.
        std::size_t native_size;

        /// Maximum CDR size including encapsulation for default representation.
        std::size_t max_serialized_size;
    };
    /**
     * @brief RAII admission for one service-wide in-flight delivery.
     * Successful construction increments the counter; destruction decrements it
     * after sample ownership has been released, including on error paths.
     */
    class DeliveryAdmission final
    {
      public:
        /// @brief Attempt admission. @param owner Instance to admit against.
        explicit DeliveryAdmission(RemoteServiceInstance &owner) noexcept;

        /// @brief Release successful admission.
        ~DeliveryAdmission();
        DeliveryAdmission(const DeliveryAdmission &) = delete;
        DeliveryAdmission &operator=(const DeliveryAdmission &) = delete;
        DeliveryAdmission(DeliveryAdmission&&) = delete;
        DeliveryAdmission& operator=(
            DeliveryAdmission&&) = delete;

        /// @return True if admission succeeded.
        explicit operator bool() const noexcept
        {
            return admitted_;
        }

      private:
        /// Instance that owns the admission counter.
        RemoteServiceInstance &owner_;

        /// Whether construction successfully admitted the delivery.
        bool admitted_;
    };
    /**
     * @brief Take ownership of the retained skeleton.
     * @param key Configured service identity.
     * @param skeleton Skeleton to move into this instance.
     * @param serializer Borrowed serializer.
     */
    RemoteServiceInstance(ServiceKey key, GenericSkeleton &&skeleton,
                          const dds::DynamicSerializer &serializer);
    /**
     * @brief Atomically check admission and increment the in-flight counter.
     * @return True if admitted.
     */
    bool BeginDelivery() noexcept;
    /**
     * @brief Release one admission and notify drain waiters at zero.
     * @pre A successful admission exists.
     */
    void EndDelivery() noexcept;
    /**
     * @brief Close admission and wait for all admitted events to finish.
     * Releases delivery_mutex_ while waiting.
     * @pre Caller does not own an active admission.
     */
    void CloseAndDrainDelivery() noexcept;

    /// Service identity for diagnostics.
    const ServiceKey key_;

    /// Owned skeleton retained across Offer/StopOffer.
    GenericSkeleton skeleton_;

    /// Borrowed serializer.
    const dds::DynamicSerializer &serializer_;

    /// Immutable event registry after creation.
    std::map<EventId, EventContext> events_;

    /// Serializes actual middleware lifecycle operations.
    std::mutex operation_mutex_;

    /// Protects admission, offer state and in-flight count.
    mutable std::mutex delivery_mutex_;

    /// Signals completion of the last admitted delivery.
    std::condition_variable delivery_drained_;

    /// Count across all events of this service.
    std::size_t in_flight_deliveries_{0};

    /// Temporary admission gate.
    bool accepting_delivery_{false};

    /// Actual middleware offer state.
    bool offered_{false};

    /// Permanent flag preventing reopening.
    bool shutting_down_{false};
};
} // namespace dds_gateway::service
#endif
