# S++

S++ is a lightweight source-to-source compiling programming language targeting C.

## Getting Started

### Dependencies

* `gcc` or `clang`
* `libc`
* `tar` (optional)
* `curl` (optional)

Last 2 may be needed for package manager to work.

### Installing

#### Build from Source

1. Clone the repository:
   ```bash
   git clone https://github.com/fds-studio/spp.git
   cd spp
   ```
2. Run the installation script as root (`gcc` and a POSIX environment are required):
   ```bash
   chmod +x install.sh
   # writing to /usr requires sudo
   sudo ./install.sh
   ```
   This compiles `sppc` and `spm`, installs them to `/usr/local/bin`, and copies the standard library to `/usr/local/lib/spp/lib`.

#### Pre-compiled

Download the S++ Development Kit on [GitHub Releases](<https://github.com/fds-studio/spp/releases>) page.

### Executing program

#### Option 1: Compile and Run a Single File (`sppc`)
1. Create a source file named `hello.spp`:
   ```spp
   declare function Main() {
       printf("Hello, World!");
       exit 0;
   }
   ```
2. Compile `hello.spp` into a native executable and run it:
   ```bash
   sppc hello.spp -o hello
   ./hello
   ```

#### Option 2: Run via Workspace Project Manager (`spm`)
1. Initialize a new S++ workspace:
   ```bash
   spm init
   ```
2. Build and run the project:
   ```bash
   spm build
   ./src/SPPOutput/project
   ```
   > Replace *"project"* with your project name, which you created on `spm init`.

#### Option 3: Interactive REPL
Launch the interactive S++ shell to evaluate expressions and statements line by line:
```bash
sppc repl
```

## Platform Support

At the moment, S++ is only confirmed to work on Linux distributions and it may also work on macOS (untested). On Windows, please use an environment like WSL.

## Documentation

Documentation is available at [DOCUMENTATION.md](DOCUMENTATION.md).

## Contributors

* [f35clt2](https://github.com/f35clt2) - Founder

## License

This project is licensed under **AGPL-3.0**, with the standard libraries licensed under **LGPL-3.0**. See [LICENSE.md](LICENSE.md), [LICENSE-AGPL-3.0](LICENSE-AGPL-3.0), and [LICENSE-LGPL-3.0](LICENSE-LGPL-3.0) for details.