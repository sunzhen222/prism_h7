# Rust base64

固件通过 C ABI 调用 Rust `no_std` 静态库，使用 base64 0.22.1，关闭默认特性，不使用堆分配。保持现有 C 启动、FreeRTOS 和链接脚本。Rust panic 会停留在循环中，不跨 C ABI 展开栈。

首次准备（需要 Rust/Cargo，已验证 Rust 1.75.0）：

```powershell
rustup target add thumbv7em-none-eabihf
```

然后在工程根目录执行 ` .\build.bat`。CMake 自动调用 Cargo，以 Cortex-M7、hard-float ABI 构建 release 静态库并链接进固件；产物位于 `build/rust/`。首次构建需要下载依赖，`Cargo.lock` 固定依赖版本。模拟器使用同一份 Rust 源码构建主机静态库；Windows MinGW 环境需先执行 `rustup target add x86_64-pc-windows-gnu`。

Rust 仅提供 `RustBase64Encode()` 和 `RustBase64Decode()` 两个 C ABI 接口，声明位于 `src/utils/rust_base64.h`。C 调用方传入输入地址、输入长度、输出地址及输出容量。返回值为实际写入字节数，负值表示错误：-1 参数无效，-2 输出容量不足，-3 base64 数据无效。接口不添加字符串结束符。两个指针即使长度为零也必须非空，缓冲区必须有效且不重叠；失败时丢弃输出内容。

烧录后通过 USART1 发送 `#rust base64: hello\n`（末尾为实际换行）。`src/test/test_cmd.c` 中的 `RustBase64Func()` 将用户输入的字符串传给 Rust 编码接口，并打印 base64 结果：

```text
aGVsbG8=
```

命令沿用现有参数解析，只接受一个不含空格或制表符的字符串参数；参数数量不符时打印用法。没有自测或固定测试向量。base64 结果按原始大小写输出。

依赖文档：https://docs.rs/base64/0.22.1/base64/
