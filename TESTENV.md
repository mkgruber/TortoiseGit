# Test Environments & Verification Guide (Phase 1 Port)

> Shared file — commit verbatim, unmodified (see `PORTING.md` §4).

## 1. Environments overview

| Environment | Purpose | Notes |
|---|---|---|
| **WSL Debian 13 (local)** | primary local Linux build + test machine | preinstalled on this Windows machine, shared by all three clones; verified end-to-end with a smoke build |
| **GitHub Actions, `ubuntu-latest`** | CI on every PR / branch push | one workflow per component; must be green on your PR |
| **Docker (optional)** | reproducible container build env | Docker Desktop is running on this machine; base image owned by Agent 1 (`port/docker/`) |

## 2. Local environment: WSL Debian 13 (verified working)

- Distro name: `Debian` (Debian 13 "trixie"), 20 CPU cores, ~8 GB RAM, user `capy` (root via `wsl -d Debian -u root`, no password needed that way).
- Clones are visible from WSL at `/mnt/d/Repos/tortoise_git/TortoiseGit_Agent{1,2,3}`; `git safe.directory` is preconfigured for all three.
- **Keep build directories inside the Linux filesystem** (e.g. `~/build/<component>`) — building on `/mnt/d` (drvfs) is very slow. Sources stay on `/mnt/d`.
- The distro auto-shuts-down when idle (normal; `/tmp` is wiped between boots — don't rely on it across calls).
- Three agents share one WSL VM: cap build parallelism at **`-j6`**.
- Missing root packages (unlikely): `wsl -d Debian -u root -- apt-get install -y <pkg>`.

Preinstalled toolchain (all verified on this machine):

| Tool | Version | Debian package |
|---|---|---|
| gcc / g++ | 14.2 | build-essential |
| clang | 19 | clang |
| CMake | 3.31.6 | cmake |
| Ninja | 1.12.1 | ninja-build |
| libgit2 | 1.9.0 | libgit2-dev (+ libssh2-1-dev comes with it) |
| Catch2 | 3.7.1 | catch2 — `find_package(Catch2 REQUIRED)`, link `Catch2::Catch2WithMain` |
| Qt 6 Widgets + dev tools | 6.8.2 | qt6-base-dev, qt6-base-dev-tools, qt6-tools-dev, libgl1-mesa-dev, **plus X11/XKB dev**: libxkbcommon-dev libx11-dev libx11-xcb-dev libxcb1-dev libxcb-xkb-dev libxcb-xinerama0-dev libxext-dev libxfixes-dev libxi-dev libxrender-dev |
| Python 3 + pytest | 3.13.5 | python3, python3-pytest |
| Nautilus Python bindings | Nautilus-4.0 GIR | python3-nautilus, python3-gi — use `gi.require_version("Nautilus", "4.0")` + `from gi.repository import Nautilus`; there is **no** legacy `import nautilus` module |
| shellcheck / desktop-file-utils | — | for shell + packaging work |
| git (inside WSL) | 2.47.3 | git |

### 2.1 Critical: linking libgit2 (portable, verified pattern)

Use **pkg-config**, not the CMake config:

```cmake
find_package(PkgConfig REQUIRED)
pkg_check_modules(GIT2 REQUIRED IMPORTED_TARGET libgit2)
target_link_libraries(yourtarget PRIVATE PkgConfig::GIT2)
```

Do **not** use `find_package(git2)` / `libgit2::libgit2package`: on this Debian (and minimal images) linking fails on a missing unversioned `libgssapi_krb5.so` (no `libkrb5-dev` exists in trixie). The pkg-config path links `-lgit2` and resolves versioned SONAMEs — works on Debian 13 and GitHub's ubuntu runners alike. The same applies to your CI workflow: install `libgit2-dev` and use pkg-config.

### 2.2 Critical: how to run commands in WSL (quoting pitfalls)

`wsl.exe` mangles inline arguments and runs them through the Linux default shell — inline `$VARS`, `bash -lc 'scripts'` and complex quotes break silently. **Always use the script-file pattern:**

1. Write your commands to a shell script **with LF line endings** (Windows CRLF breaks bash; after writing a script from Windows, run `sed -i 's/\r$//' <file>` once).
2. Execute it with:

```bash
MSYS_NO_PATHCONV=1 wsl -d Debian -- bash /mnt/d/Repos/tortoise_git/TortoiseGit_AgentN/port/<component>/scripts/<script>.sh
```

`MSYS_NO_PATHCONV=1` stops Git Bash from rewriting `/mnt/...` into Windows paths. Each agent ships such scripts as part of their component (see your `TASK.md`) — they are deliverables, not throwaway helpers. Simple `$`-free one-liners (plain `apt`, `ls`) are safe inline.

### 2.3 Verified reference build (smoke test that passed on this machine)

Configure + build + ctest + Qt-offscreen run all green with: CMake ≥3.16, `find_package(Qt6 COMPONENTS Widgets REQUIRED)`, Catch2 via system package, libgit2 via pkg-config, `QT_QPA_PLATFORM=offscreen`, Ninja generator, gcc 14. Match these choices and your build works here and in CI.

## 3. CI: GitHub Actions

- Each component adds `.github/workflows/port-<component>.yml` (ownership: `PORTING.md` §4).
- Trigger on: `pull_request` and `push` to `port/**` branches; runner: `ubuntu-latest`.
- The workflow installs its own dependencies via `apt` (same package sets as §2, including the X11/XKB dev list for anything touching Qt), configures with Ninja, builds, runs the component's tests (`ctest` / `pytest` / `shellcheck` / `desktop-file-validate`), and uploads logs as artifacts on failure (`if: failure()`).
- CI on your PR must be green before you report done. If it fails: fix locally in WSL, append commits, push again. Never rewrite pushed history.

## 4. PR creation (GitHub connector — not the gh CLI)

`gh` is **not authenticated** on this machine — do not use it. Git push over HTTPS works (credentials are configured). Create the PR via the GitHub connector in `run_typescript`:

```ts
const pr = await tools.connector_github_app.create_pull_request({
  owner: "mkgruber",
  repo: "TortoiseGit",
  base: "master",
  head: "port/<component>-phase1",
  title: "Port (phase 1): <summary>",
  body: "## What\n## Why\n## How tested\n(local WSL Debian 13 + CI evidence)"
});
```

Verify it exists with `tools.connector_github_app.list_pull_requests({ owner: "mkgruber", repo: "TortoiseGit", base: "master", perPage: 10, fields: ["number", "title", "head", "html_url", "state"] })`. Then poll the PR's checks until CI finishes before reporting done.

## 5. Definition of done (per agent)

- [ ] Builds clean in WSL Debian 13 (`-Wall -Wextra`, no warnings-as-errors)
- [ ] All tests pass locally (ctest / pytest / shellcheck / desktop-file-validate)
- [ ] Nothing touched outside your ownership (`git diff --stat master...` proves it)
- [ ] Component `README.md` documents build, usage, and test instructions
- [ ] Branch `port/<component>-phase1` pushed; PR opened against `master`; CI green on the PR
- [ ] Final report: PR URL, scope summary, test evidence
