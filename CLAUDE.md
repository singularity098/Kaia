# CLAUDE.md

Kaia is a fast, lightweight drum sampler that plays Akai MPC programs and expansions directly.

## Git workflow
- Solo project: commit and push directly to `main`. No feature branches or PRs
  unless the owner explicitly asks.
- If the session starts on its own branch (common in Claude Code on the web), don't
  commit to or push that branch. Commit on `main` (or push with `git push origin HEAD:main`).

## Release signing
- The workflow signs the APK with the release key from repository secrets.
  Don't generate or commit a keystore, or change the signing setup, without asking.