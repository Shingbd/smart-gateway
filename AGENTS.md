# Repository Guidelines

## Project Structure & Module Organization

This is a C-based embedded Home Gateway project using CMake build system:

```
Home_gateway/
├── src/                    # Source code modules
│   ├── app/               # Application layer
│   ├── common/            # Common utilities
│   ├── core/              # Core functionality
│   ├── driver/            # Hardware drivers
│   └── protocol/          # Communication protocols
├── include/               # Header files (mirrors src structure)
├── test/                  # Test programs
├── docs/                  # Documentation
├── build/                 # Build output directory
└── CMakeLists.txt         # Root build configuration
```

## Build, Test, and Development Commands

```bash
# Configure build system
cmake -B build -S .

# Build all targets
cmake --build build

# Or using make in build directory
cd build && make

# Run tests
make test
# or
ctest --test-dir build

# Run specific MQTT test
./build/test/mqtt_test --mock
```

## Coding Style & Naming Conventions

- **Language**: C11 standard
- **Indentation**: 4 spaces (configured in .vscode/c_cpp_properties.json)
- **Naming**: Snake_case for functions and variables
- **Headers**: Organized by module in `include/` directory
- **File extensions**: `.c` for source, `.h` for headers

No specific linting tools configured - follow project's existing patterns.

## Testing Guidelines

- **Framework**: Custom test framework with CTest integration
- **Test location**: `test/` directory
- **MQTT testing**: Use `--mock` flag for testing without MQTT broker
- **Build tests**: Tests are built automatically with main project
- **Run tests**: `make test` or `ctest` from build directory

## Commit & Pull Request Guidelines

- **Commit format**: Chinese descriptions, brief and descriptive
  - Examples: "设备管理编写", "MQTT架构完成", "移动usart到driver"
- **Branch merging**: Use merge commits for feature integration
- **PR requirements**: Not specified - follow conventional practices

## Architecture Overview

This project follows a modular architecture with platform abstraction:

- **MQTT Platform Layer**: Abstracts MQTT functionality for testing
- **Driver Layer**: Hardware-specific implementations
- **Protocol Layer**: Communication protocols (MQTT, Zigbee, Bluetooth)
- **Core Layer**: Device management and business logic
- **App Layer**: Main application entry point

The project supports both TSPi embedded environment and Ubuntu development environment through build configuration.
