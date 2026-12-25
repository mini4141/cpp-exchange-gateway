# How AI tools were used

An AI coding agent (Claude Code) wrote most of the code, tests, infrastructure and documents in this repository from the rules in `CLAUDE.md` and the specification in `SPECS.md`.

What keeps that output honest:

- The claims are tested, not stated: the restart drill compares the ledger with the exchange's own trade list, and a counting `operator new` proves that the hot path does not allocate.
- ThreadSanitizer, AddressSanitizer, clang-tidy and two compilers (GCC and MSVC) check the C++ code.
- The database enforces the money rules (unique execution id, balanced entries), so a mistake in the gateway cannot book a wrong fill silently.
- CI repeats every layer that does not need the cloud.
