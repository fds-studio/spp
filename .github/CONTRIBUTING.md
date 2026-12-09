# Contributing to S++

Thanks for your interest in contributing to S++!

Please read our [Code of Conduct](CODE_OF_CONDUCT.md) before participating.

## Before You Start

* **Major Changes:** If you want to propose big changes to the language syntax or compiler architecture, please open an issue first to discuss it before writing a lot of code.
* **Branch Workflow:**
  * `main` holds stable releases.
  * `dev` is the active development branch for upcoming releases.
  * Target all Pull Requests to the `dev` branch.

## Development & Testing

Before opening a pull request, make sure your changes meet these requirements:

1. `sppc` itself must compile cleanly under C99 with strict warnings enabled.

2. Your compiled `sppc` binary must compile and run `tests/test.spp` without any errors:
   ```bash
   sppc tests/test.spp -o output --allow-foreign && ./output
   ```

3. If your PR introduces a new syntax feature or language behavior, you must add test cases covering it to `tests/test.spp`.

4. Keep changes focused and match the formatting and conventions of the surrounding C99 code.

## AI-Assisted Contributions

AI-generated, AI-refined, or AI-assisted code is permitted, provided you actually understand what it does, it passes all build and test checks above, and you aren't trying to rewrite the entire compiler into another language.

## Licensing

By submitting a contribution to this repository, you agree that your work will be licensed under the project's existing licenses:

* **Compiler & Core Tooling:** [AGPL-3.0](LICENSE-AGPL-3.0)
* **Standard Libraries:** [LGPL-3.0](LICENSE-LGPL-3.0)

See [LICENSE.md](../LICENSE.md) for more details.
