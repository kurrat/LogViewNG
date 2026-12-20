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

   A new or changed parser needs a made-up log in `tests/samples/` and its line in `EXPECTED` in
   `tests/run_tests.py`.
5. If you changed the window, try it in the light and the dark theme.
6. Open a pull request against `develop`. GitHub runs the build and the checks on it.

Keep a pull request to one topic. LogViewNG stays a single program without extra DLLs, so please ask
before adding a library. AI-assisted code is fine if you understand it, have tested it and can
answer for it.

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
