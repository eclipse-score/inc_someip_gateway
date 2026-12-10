# Communication architecture

Outbound: native mw::com sample → GenericProxy → dynamic CDR serialization into SOCom sample → DDSD → configured DDS writers. Inbound: DDS reader → serialized sample sink → SOCom → RemoteServiceManager → GenericSkeleton allocation → direct deserialization → native Send. The shared control plane gates both directions using logical availability and generation. Gatewayd is the ASIL-B target and DDSD QM; this is architectural allocation, not qualification.

[Gatewayd design](../../../design/gatewayd/README.md) · [DDSD design](../../../design/ddsd/README.md) · [Transport](../../../design/socom_transport/README.md)
