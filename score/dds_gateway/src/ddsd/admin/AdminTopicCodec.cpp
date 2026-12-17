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
#include "score/dds_gateway/include/ddsd/admin/AdminTopicCodec.h"

#include "score/dds_gateway/include/error/DdsGwError.h"

#include <cstring>

namespace dds_gateway::ddsd::admin
{

namespace
{

// Same convention as DynamicSerializer.cpp: CDRv1 encapsulation header is
// {0x00, 0x01, 0x00, 0x00} little-endian, {0x00, 0x00, 0x00, 0x00} big-endian.
enum class Endianness
{
    Little,
    Big
};

/**
 * @brief Computes the native endianness of the host architecture.
 * @return Endianness::Little or Endianness::Big.
 */
Endianness HostEndianness()
{
    const std::uint32_t i = 1;
    char c = 0;
    std::memcpy(&c, &i, 1);
    return (c == 1) ? Endianness::Little : Endianness::Big;
}

constexpr std::size_t kMaxGuidLength = 64; // must match AdminTopicSchema.h's guid maxLength

/**
 * @brief Calculates an aligned memory offset given a starting offset and alignment boundary.
 * @param offset Current offset.
 * @param alignment Alignment boundary required.
 * @return The next offset fulfilling the alignment requirement.
 */
std::size_t AlignUp(std::size_t offset, std::size_t alignment)
{
    return (offset + alignment - 1) & ~(alignment - 1);
}

/**
 * @brief Appends an aligned primitive value into a dynamically resized buffer.
 * @param buf The target byte buffer.
 * @param offset Tracking reference for current buffer position (updated upon write).
 * @param value The primitive value to write.
 * @param alignment The alignment requirement for the specified type.
 */
template <typename T>
void WriteAligned(std::vector<std::uint8_t>& buf, std::size_t& offset, T value, std::size_t alignment)
{
    offset = AlignUp(offset, alignment);
    if (buf.size() < offset + sizeof(T))
    {
        buf.resize(offset + sizeof(T));
    }
    std::memcpy(buf.data() + offset, &value, sizeof(T));
    offset += sizeof(T);
}

} // namespace

/**
 * @brief Fully encodes an AdminTopicSample into CDR buffer layout.
 *
 * @param sample Logical structure representing an admin topic announcement.
 * @return Vector of bytes containing the CDR payload.
 */
score::Result<std::vector<std::uint8_t>> EncodeAdminTopicSample(const AdminTopicSample& sample)
{
    if (sample.guid.size() >= kMaxGuidLength)
    {
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }

    std::vector<std::uint8_t> buf;
    buf.reserve(64 + sample.guid.size());
    buf.resize(4);
    std::size_t offset = 0;

    buf[0] = 0x00;
    buf[1] = (HostEndianness() == Endianness::Little) ? 0x01 : 0x00;
    buf[2] = 0x00;
    buf[3] = 0x00;
    offset = 4;

    // Field order matches AdminTopicSchema.h::kAdminTopicSchemaJson exactly.
    WriteAligned<std::uint16_t>(buf, offset, sample.key.provider_id, alignof(std::uint16_t));
    WriteAligned<std::uint16_t>(buf, offset, sample.key.service_id, alignof(std::uint16_t));
    WriteAligned<std::uint16_t>(buf, offset, sample.key.instance_id, alignof(std::uint16_t));

    // guid: CDR string = 4-byte length (incl. null terminator) + chars + null.
    offset = AlignUp(offset, alignof(std::uint32_t));
    const std::uint32_t guid_len = static_cast<std::uint32_t>(sample.guid.size() + 1);
    if (buf.size() < offset + sizeof(std::uint32_t))
    {
        buf.resize(offset + sizeof(std::uint32_t));
    }
    std::memcpy(buf.data() + offset, &guid_len, sizeof(std::uint32_t));
    offset += sizeof(std::uint32_t);
    if (buf.size() < offset + guid_len)
    {
        buf.resize(offset + guid_len);
    }
    std::memcpy(buf.data() + offset, sample.guid.c_str(), guid_len);
    offset += guid_len;

    WriteAligned<std::uint8_t>(buf, offset, static_cast<std::uint8_t>(sample.state), alignof(std::uint8_t));
    WriteAligned<std::uint32_t>(buf, offset, sample.epoch, alignof(std::uint32_t));

    buf.resize(offset);
    return buf;
}

/**
 * @brief Fully decodes a CDR buffer layout into an AdminTopicSample.
 *
 * @param data Memory pointer to the start of the CDR payload.
 * @param size Exact size of the provided CDR buffer in bytes.
 * @return The logically structured AdminTopicSample on success.
 */
score::Result<AdminTopicSample> DecodeAdminTopicSample(const void* data, std::size_t size)
{
    if (data == nullptr || size < 4)
    {
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }

    const auto* bytes = static_cast<const std::uint8_t*>(data);
    // NOTE: endianness of the incoming stream (bytes[1]) is not currently
    // checked/swapped -- this assumes ddsd only ever talks to other ddsd
    // instances on the same architecture family. Add a byte-swap path
    // (mirroring DynamicSerializer::deserialize) if that assumption stops
    // holding for your deployment.
    std::size_t offset = 4;

    auto read_aligned = [&](std::size_t alignment,
                             std::size_t field_size) -> score::Result<const std::uint8_t*> {
        offset = AlignUp(offset, alignment);
        if (offset + field_size > size)
        {
            return score::MakeUnexpected(dds::DdsGwError::BadParameter);
        }
        const std::uint8_t* ptr = bytes + offset;
        offset += field_size;
        return ptr;
    };

    AdminTopicSample sample{};

    auto provider_ptr = read_aligned(alignof(std::uint16_t), sizeof(std::uint16_t));
    if (!provider_ptr.has_value())
    {
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }
    std::memcpy(&sample.key.provider_id, provider_ptr.value(), sizeof(std::uint16_t));

    auto service_ptr = read_aligned(alignof(std::uint16_t), sizeof(std::uint16_t));
    if (!service_ptr.has_value())
    {
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }
    std::memcpy(&sample.key.service_id, service_ptr.value(), sizeof(std::uint16_t));

    auto instance_ptr = read_aligned(alignof(std::uint16_t), sizeof(std::uint16_t));
    if (!instance_ptr.has_value())
    {
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }
    std::memcpy(&sample.key.instance_id, instance_ptr.value(), sizeof(std::uint16_t));

    auto len_ptr = read_aligned(alignof(std::uint32_t), sizeof(std::uint32_t));
    if (!len_ptr.has_value())
    {
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }
    std::uint32_t guid_len = 0;
    std::memcpy(&guid_len, len_ptr.value(), sizeof(std::uint32_t));
    if (guid_len == 0 || guid_len > kMaxGuidLength || offset + guid_len > size)
    {
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }
    sample.guid.assign(reinterpret_cast<const char*>(bytes + offset), guid_len - 1);
    offset += guid_len;

    auto state_ptr = read_aligned(alignof(std::uint8_t), sizeof(std::uint8_t));
    if (!state_ptr.has_value())
    {
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }
    sample.state = static_cast<AvailabilityState>(*state_ptr.value());

    auto epoch_ptr = read_aligned(alignof(std::uint32_t), sizeof(std::uint32_t));
    if (!epoch_ptr.has_value())
    {
        return score::MakeUnexpected(dds::DdsGwError::BadParameter);
    }
    std::memcpy(&sample.epoch, epoch_ptr.value(), sizeof(std::uint32_t));

    return sample;
}

} // namespace dds_gateway::ddsd::admin
