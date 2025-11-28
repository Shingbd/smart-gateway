# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Build System

This is a CMake-based C project targeting both Ubuntu (x86_64) and TSPI (ARM64) environments.

### Building the Project

```bash
# Create build directory
mkdir -p build
cd build

# Configure for Ubuntu environment
cmake -DRUN_ENVIRONMENT=ubuntu ..

# Configure for TSPI environment (cross-compilation)
cmake -DRUN_ENVIRONMENT=tspi ..

# Build the project
make

# The executable will be: build/home_gatway
```

### Build Dependencies

- **MQTT Library**: Uses Eclipse Paho MQTT C library located in `lib/paho.mqtt.c_result/`
- **Cross-compiler**: Uses `aarch64-linux-gnu-gcc` for TSPI builds
- **Thread library**: Automatically links pthread via `CMAKE_THREAD_LIBS_INIT`

## Architecture

### Layered Architecture

The project follows a clean layered architecture:

```
┌─────────────────────────────────────────┐
│              Application                │  (src/app)
├─────────────────────────────────────────┤
│               Core Layer                │  (src/core)
├─────────────────────────────────────────┤
│             Protocol Layer              │  (src/protocol)
├─────────────────────────────────────────┤
│              Driver Layer               │  (src/driver)
├─────────────────────────────────────────┤
│              Common Layer               │  (src/common)
└─────────────────────────────────────────┘
```

### Key Components

- **Main Thread** (`src/main.c`): Entry point with signal handling and MQTT service spawning
- **Device Management** (`src/core/device_manage*.c`): Central device registry with type-based management
- **MQTT Platform** (`src/protocol/mqtt_platform*.c`): Abstraction layer for MQTT client operations
- **Driver Layer** (`src/driver/`): Hardware abstraction including USART communication
- **Protocol Layer**: MQTT, Zigbee, and Bluetooth protocol implementations

### Device Management System

The core device management system supports:
- **Device Types**: Switch, Number, Mode, Sensor devices
- **Device States**: Online, Offline, Error, Maintenance
- **Group-based Management**: Devices organized by groups
- **Logging System**: Circular buffer for device event logs
- **Type-safe Control**: Union-based parameter storage for different device types

### MQTT Integration

The project uses an interface-based MQTT design:
- **Abstract Interface**: `mqtt_client_interface_t` defines operation contracts
- **Multiple Implementations**: Real MQTT client and mock for testing
- **Threading**: MQTT service runs in dedicated thread
- **Callback System**: Message and state change callbacks
- **Topics**: Uses "tspi0", "zigbee2mqtt", and "mqtt" topics

### Memory Management

- Uses linked lists (`src/common/list.c`) for device and log storage
- Device IDs are auto-assigned from `next_device_id` counter
- Log storage is circular with configurable maximum count

### Threading Model

- **Main Thread**: Signal handling and program lifecycle
- **MQTT Thread**: MQTT communication, publishing device status every 2 seconds
- **Shared State**: Uses `volatile sig_atomic_t exit_flag` for safe thread termination

## Development Notes

### Cross-Platform Development

The build system automatically switches compilers and libraries based on `RUN_ENVIRONMENT`:
- Ubuntu: Uses `gcc`, local MQTT libraries
- TSPI: Uses `aarch64-linux-gnu-gcc`, same MQTT libraries

### Testing Strategy

- MQTT platform has mock implementation (`mqtt_platform_mock.c`)
- Device management includes comprehensive error handling
- Signal-based graceful shutdown implemented