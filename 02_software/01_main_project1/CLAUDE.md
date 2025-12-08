# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Home Gateway IoT Project

This is a C-based embedded IoT gateway system designed for ARM Cortex-A53 (cross-compiled for Linux) that bridges multiple IoT protocols (Zigbee, MQTT, Modbus) and provides device management capabilities.

## Build System & Commands

### Build Configuration
The project uses CMake with cross-compilation support for ARM (tspi) and x86 (ubuntu):

```bash
# Configure build for target environment
cmake -DRUN_ENVIRONMENT=tspi .  # For ARM target (default)
cmake -DRUN_ENVIRONMENT=ubuntu .  # For x86 Ubuntu development

# Build the project
make

# Or use the build targets
make home_gatway          # Build main binary
make -j4                 # Parallel build
```

### Custom Build Targets
- `make build-and-deploy` - Build and SCP binary to device (192.168.2.185:/home/sky/)
- `make deploy` - Deploy already built binary
- `make distclean` - Clean all build artifacts

### Binary Location
Built binaries are located at: `bin/home_gatway`

### Third-party Dependencies
- **Paho MQTT Client** (v1.3) - Eclipse MQTT client library
- **libmodbus** (v5.1.0) - Modbus protocol library
- Libraries are pre-compiled for ARM64 in `5_lib/` directory

## Architecture Overview

### Core Components Structure
```
Home Gateway/
├── 1_core/           # Core system functionality and main application
├── 2_untils/        # Utility libraries (logging, data structures)
├── 3_protocol/      # Protocol implementations (mqtt, zigbee, modbus)
├── 4_driver/        # Hardware drivers (usart/serial)
├── 5_lib/           # Third-party libraries
└── 6_build/         # Build artifacts and CMake configuration
```

### Key Architectural Patterns

#### Multi-Protocol Gateway Architecture
The system implements a protocol abstraction layer where devices communicate via different protocols (Zigbee wireless, MQTT messaging, Modbus industrial) that are translated and managed through a unified device management system.

#### High-Performance Async Logging System
Located in `2_untils/log/`, this is a production-grade logging component with:
- Lock-free ring buffer for 100,000+ logs/sec throughput
- Multi-output support (console, file, network)
- Thread-safe multi-producer, single-consumer pattern
- Memory pool management for zero-allocation logging
- Platform abstraction layer for cross-platform compatibility

#### Device Management Framework
Located in `1_core/device/`, provides:
- Unified device registry supporting multiple device types (switches, sensors, numeric devices)
- Device lifecycle management (add, remove, update, control)
- State monitoring and logging
- Group-based device organization

## Protocol Implementation Details

### MQTT Integration (`3_protocol/mqtt/`)
- Uses Eclipse Paho MQTT client library
- Supports QoS levels 0, 1, 2
- Asynchronous message handling with callbacks
- Current implementation publishes device status to "zigbee2mqtt" and "mqtt" topics
- Connects to broker with configurable client ID and credentials

### Modbus Support (`3_protocol/modbus/`)
- RTU serial implementation for industrial device communication
- Supports reading/writing coils, holding registers, input registers
- Configurable serial parameters (baud rate, parity, stop bits)

### Zigbee Framework (`3_protocol/zigbee/`)
- Basic framework structure for Zigbee wireless protocol
- Device configuration management (address, network ID, channel)
- Currently has placeholder implementation ready for protocol-specific code

### UART/Serial Driver (`4_driver/usart/`)
- Linux serial port communication (`/dev/ttyS3`)
- Configurable parameters for different serial devices
- Recent performance optimizations implemented (see git history)

## Development Guidelines

### Code Organization Principles
- **Modular Design**: Each protocol/driver has its own directory with clear interfaces
- **Platform Abstraction**: All platform-specific code isolated in platform layers
- **Error Handling**: Consistent error code schemes across modules
- **Thread Safety**: Critical sections properly protected with mutexes and atomic operations

### Logging Usage
Always use the high-performance logging system instead of printf:
```c
#include "log.h"
#include "platform_linux.h"

// Initialize logging system (usually done in main)
platform_linux_init();
log_register_platform(get_linux_platform_interface());

// Use logging macros
LOG_INFO("MQTT connected to broker");
LOG_ERROR("Failed to open serial device: %s", device_path);
LOG_DEBUG("Device state changed: %d", new_state);
```

### Memory Management Patterns
- The system uses custom memory pools in performance-critical areas
- Device management uses linked list utilities from `2_untils/list/`
- Always check return values from memory allocation functions
- Use RAII-style cleanup patterns for resource management

### Device Management API
When working with devices, use the unified device management interface:
```c
#include "device_manage.h"

// Device types: DEVICE_TYPE_SWITCH, DEVICE_TYPE_NUMBER, DEVICE_TYPE_MODE, DEVICE_TYPE_SENSOR
// Device states: DEVICE_STATE_ONLINE, DEVICE_STATE_OFFLINE, DEVICE_STATE_ERROR

device_manager_t *manager = malloc(sizeof(device_manager_t));
device_manager_init(manager, 100);  // Max 100 log entries

// Add device
device_info_t device = {
    .type = DEVICE_TYPE_SWITCH,
    .state = DEVICE_STATE_ONLINE,
    // ... other fields
};
device_manager_add(manager, &device);
```

## Performance Considerations

### Serial Communication Optimization
The UART driver has been recently optimized for performance:
- Target throughput: 54-68 KB/s (improved from 11.5 KB/s)
- CPU usage reduced from 8-12% through buffering optimizations
- Implementation uses non-blocking I/O where possible

### Async Logging Performance
- Throughput: 100,000+ logs/sec
- Latency: <10μs per log entry
- Memory usage: <1MB during normal operation
- Uses lock-free atomic operations for thread safety

## Current Implementation Status

### Completed Features
- ✅ Multi-protocol framework architecture
- ✅ High-performance async logging system
- ✅ Device management and registry
- ✅ MQTT client integration
- ✅ Modbus RTU support
- ✅ Serial/UART communication with optimizations
- ✅ Cross-platform build system
- ✅ Thread-safe data structures

### Known Limitations
- **Configuration**: Settings are hardcoded in source/CMakeLists.txt - no runtime configuration
- **Security**: MQTT communication uses plain text (no TLS/SSL)
- **Zigbee**: Protocol implementation is incomplete
- **Web Interface**: No web UI or REST API for device management
- **Automation**: No rule engine for smart home automation
- **OTA Updates**: No over-the-air firmware update mechanism

## Testing and Deployment

### Deployment Target
- **Device**: ARM Cortex-A53 embedded system
- **IP Address**: 192.168.2.185 (hardcoded in build targets)
- **User**: sky (used in SCP deployment targets)
- **Library Paths**: `/home/sky/paho.mqtt.c_result/lib:/home/sky/libmodbus-aarch64/lib`

### Running the Application
```bash
# On target device
./bin/home_gatway

# The application will:
# 1. Initialize logging system
# 2. Connect to MQTT broker
# 3. Start device management
# 4. Begin periodic status publishing
# 5. Handle graceful shutdown on signals
```

### Signal Handling
The application implements graceful shutdown with signal handlers for SIGINT and SIGTERM.

## Development Environment Setup

### Cross-Compilation Requirements
- GCC cross-compiler: `aarch64-linux-gnu-gcc`
- CMake 3.10+
- ARM64 versions of third-party libraries in `5_lib/`

### Local Development
For local development on Ubuntu x86:
```bash
cmake -DRUN_ENVIRONMENT=ubuntu .
make
./bin/home_gatway  # Will run but expect serial device /dev/ttyS3
```

## Future Development Areas

When extending this gateway, focus on these high-impact areas:
1. **Configuration file system** - Replace hardcoded settings
2. **MQTT TLS encryption** - Add SSL/TLS support for secure communication
3. **Web management interface** - Add REST API and web UI for device control
4. **Device automation rules** - Implement if-then automation engine
5. **Zigbee protocol completion** - Finish the Zigbee implementation
6. **OTA update mechanism** - Add remote firmware update capabilities