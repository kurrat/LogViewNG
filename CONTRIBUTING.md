# Contributing to LogViewNG

Thank you for helping. Bug reports, ideas, samples of new log formats and code are all welcome.

## Never post real logs

Issues, discussions and pull requests are **public**. Logs often contain names, serial numbers,
server names, paths, or customer and patient data. Post only made-up lines, or a few lines in which
you have replaced everything sensitive. That goes for screenshots, too.

## Questions, bugs and ideas

- **Question?** Ask in [Discussions](https://github.com/kurrat/LogViewNG/discussions/categories/q-a).
- **Bug or idea?** Open an [issue](https://github.com/kurrat/LogViewNG/issues/new/choose).
- **New log format?** There is an issue form for that. A few made-up lines in the right format are
  the most useful part.

## Code

1. For anything bigger than a small fix, open an issue first, so we can agree on the approach
   before you spend time on it.
2. Fork the repository and branch from `develop`.
3. Build it as described in the [ReadMe](ReadMe.md#building-from-source). [CLAUDE.md](CLAUDE.md)
   describes the architecture and conventions, for people as well as for AI assistants.
4. Run the checks:

   ```
   python tests/run_tests.py
   ```

   It runs the unit tests (`lv_tests`, in `tests/unit/`) and checks the built programs on the
   sample logs. See [Tests](#tests) for what a change needs.
5. If you changed the window, try it in the light and the dark theme.
6. Open a pull request against `develop`. GitHub runs the build and the checks on it.

Keep a pull request to one topic. LogViewNG stays a single program without extra DLLs, so please ask
before adding a library. AI-assisted code is fine if you understand it, have tested it and can
answer for it.

## Tests

The core (parsers, model, search, analysis: everything in `src/` that needs no window) has unit
tests in `tests/unit/`, written with [doctest](https://github.com/doctest/doctest), which is one
header in `third_party/`. The window itself is not tested this way; try it by hand.

- **A fix** comes with a test that fails without it.
- **A new or changed parser** needs a made-up log in `tests/samples/`, its line in `EXPECTED` in
  `tests/run_tests.py`, its name in the lists in `tests/unit/test_detect.cpp` and
  `tests/unit/test_parsers.cpp`, and a test case for what is special about the format.
- **Test data is made up.** No line from a real log goes into a sample or a test, not even a
  harmless-looking one: write lines of your own in the same form, with invented names, hosts,
  paths and numbers.
- A test's name says what should be true ("a log fed in two parts parses as the whole"). Put a
  new `test_*.cpp` in the `lv_tests` list in `CMakeLists.txt`.

Run only some tests with `build/mingw-x64/bin/lv_tests.exe -tc="Nimbra*"` (by name) or
`-sf="*parsers*"` (by file); `--help` lists the rest.

## Terms for contributions

LogViewNG belongs to Roger Kurrat and is free for everyone to use, but it is not open source: see
[LICENSE.md](LICENSE.md). So that your work can become part of it, the following applies to
everything you submit for inclusion (code, texts, images, test data). By submitting it you agree:

1. **You keep your copyright.**
2. **You grant Roger Kurrat a license** to your contribution that is perpetual, worldwide,
   non-exclusive, royalty-free, irrevocable, transferable and sublicensable: to use, copy, modify,
   publish and distribute it as part of LogViewNG or otherwise, under the current or other license
   terms. This includes any patents of yours that the contribution itself would infringe.
3. **You have the right to do so.** You wrote the contribution yourself, or you may submit it under
   these terms. If your employer has rights to what you write, you have their permission. Say so in
   the pull request if it contains work by others, and under which license.
4. **No payment and no obligation.** You are not paid for contributions, and there is no obligation
   to accept or keep them. You provide them as they are, without warranty.

Contributors are credited in the Git history.
