# Error handling guide

If startup fails, inspect the first reported configuration, datatype, stack, entity or transport error. Correct the source configuration before restarting. A writer creation error can leave partial domain fanout; check each destination. Shutdown errors are distinct from startup errors.

## Implementation references

- [`src/ddsd/main.cpp`](../src/ddsd/main.cpp)
- [`src/ddsd/DdsdRuntime.cpp`](../src/ddsd/DdsdRuntime.cpp)
- [`src/ddsd/DdsPublishService.cpp`](../src/ddsd/DdsPublishService.cpp)
