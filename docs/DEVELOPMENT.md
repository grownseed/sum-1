# SUM-1 Development Guide

How to build, flash, test and release SUM-1. For architecture see
[DESIGN.md](DESIGN.md); for building compatible UAC1 ISO OUT receiver firmwares
see [USB_AUDIO_SEND_SPEC.md](USB_AUDIO_SEND_SPEC.md); for the test procedures
see [TESTING.md](TESTING.md).

**Contents:** [Prerequisites](#prerequisites) · [Host tests](#host-tests) ·
[Building the firmware](#building-the-firmware) · [Versioning](#versioning) ·
[Flashing during development](#flashing-during-development) ·
[Packaging](#packaging) · [CI and releases](#ci-and-releases) ·
[Repository conventions](#repository-conventions)

## Prerequisites

| For | You need |
| --- | --- |
| Host unit tests | Any Linux/macOS with a C11 compiler (`cc`), Node.js, and `make` |
| Firmware build | Docker (the WL82 cross-compile image) |
| USB flashing | Linux with ALSA raw-MIDI (`scripts/fm1_flash.py`), or `fm1_install.py` / WebMIDI flasher elsewhere |
| Wi-Fi debugging / audio benchmarks | Python 3 on the same LAN as the FM-1 / SMK-37 |

## Host tests

```sh
make test      # runs test_spike, test_bbs.mjs, and test_flasher.mjs
```

Covers every portable module: UAC1/USB-MIDI descriptor parsing, hub-port→channel
scheduler, PCM peaks, bus budget, stats, text/icon rendering, Wi-Fi config and mDNS,
diagnostics/capture, RPC/OTA staging (including SMK-37 split-window bounds),
the 4-channel multi-rate mixer, FX, Anti-Feedback and limiter, UI/GLO/LED/Tier-2
SMK-37 state machine, BBS protocol, and 20/36-block `.fwsc` WebMIDI flasher guards.

## Building the firmware

The firmware is cross-compiled with JieLi's `pi32v2` Clang inside a Docker image
that pins felucca-bsp and fetches the three Apache-2.0 boot/config blobs from the AC79
SDK ([`docker/Dockerfile.wl82`](../docker/Dockerfile.wl82)).

```sh
docker build -f docker/Dockerfile.wl82 -t sum1-wl82:local .      # once (downloads the toolchain + SDK)
docker run --rm -u $(id -u):$(id -g) -v $PWD:/work -w /work sum1-wl82:local make firmware      # FM-1 only
docker run --rm -u $(id -u):$(id -g) -v $PWD:/work -w /work sum1-wl82:local make firmware-all  # FM-1 + all 3 SMK-37 models
```

Target selection variables (`make firmware`): `BOARD=fm1|smk37` and
`MODEL=elite|pro|mke` (e.g. `make BOARD=smk37 MODEL=elite firmware` or `make firmware-smk37`).

Outputs in `build/fm1/` (and `build/smk37-{elite,pro,mke}/`):

| File | Purpose |
| --- | --- |
| `sum1.fwsc` / `sum1-smk37-<model>.fwsc` | Flashable package (`FM-1_8915`, `SMK-37 Elite_8915`, `SMK-37 Pro_8915`, `MKE-P37_8915`) |
| `sum1.bin` | Raw application image |
| `fm1_install.py` | Official FM-1 installer, copied from felucca-bsp |
| `LICENSE-*`, `NOTICE-*` | Third-party notices to redistribute |

Size & safety guards enforced by `scripts/build_fwsc.py`: `-DS1_NO_WIFI_OTA=1` is
passed on WL82 builds to free `.ram_text` and RAM for the **136 KiB** lossless
recorder ring buffer; `.bss` must end below `_guard0` (`0x01c7a000`), `.ram_text` must fit
within `24,576 B`, FM-1 `sum1.bin` must fit in its `581,564 B` (143-sector) slot,
and SMK-37 `sum1.bin` stays within its `65`-sector (`266,240 B`) slot budget
(aided by `-fdata-sections` and `-Oz` on non-DSP sources).

To bake Wi-Fi credentials into a development build, pass
`-e S1_WIFI_SSID=… -e S1_WIFI_PASS=…` to `docker run` (otherwise the unit's stored
config or the `SUM-1` hotspot is used).

## Versioning

The version shown in the GLO header, on the USB Tech screen and in RPC `ping` is
injected at build time, in this order:

1. `SUM1_VERSION` environment/make variable
2. `GITHUB_REF_NAME` / `GITEA_REF_NAME` when it looks like `v…` (CI tag builds)
3. `git describe --tags --abbrev=0`
4. fallback `0.4.0`

The leading `v` is stripped. So tagging `v1.0.1` and building shows `SUM-1 v1.0.1`.

## Flashing during development

| Method | Command | Notes |
| --- | --- | --- |
| **USB** (connected to the computer) | `python3 scripts/fm1_flash.py build/fm1/sum1.fwsc --yes` (or `build/smk37-elite/sum1-smk37-elite.fwsc`) | Linux ALSA raw-MIDI (20-block FM-1 & 36-block SMK-37) |
| **Browser (WebMIDI)** | [sum-1.io/#flash](https://sum-1.io/#flash) | Chrome / Edge / Opera over direct USB-C |

Wi-Fi OTA is disabled on standard WL82 builds (`-DS1_NO_WIFI_OTA=1`) so the 136 KiB
lossless wireless recorder ring fits in RAM — see [DESIGN §8](DESIGN.md#8-networking-wireless-audio-and-debug).

## Packaging

```sh
make dist          # runs tests, then builds build/dist/ and build/sum1-dist.tar.gz
make docker-build  # the exact CI container flow: make clean && make all && make dist
```

`build/dist/` contains `sum1.fwsc`, any built `sum1-smk37-{elite,pro,mke}.fwsc`
packages, `sum1.bin`, `fm1_install.py`, `fm1_flash.py`, `s1_debug.py`, `README.md`,
`LICENSE`, third-party notices and `SHA256SUMS.txt` (firmware files appear after
`make firmware` or `make firmware-all`).

## CI and releases

Gitea Actions workflows live in [`.gitea/workflows/`](../.gitea/workflows/):

| Workflow | Trigger | What it does |
| --- | --- | --- |
| `ci.yml` | push to `main`/`master`/`dev`, PRs, manual | Host tests, `make firmware-all` (when the WL82 variables below are set), `make dist`, uploads artifacts (14 days) |
| `release.yml` | tag `v*`, or manual dispatch (tag + prerelease input) | Builds with `SUM1_VERSION` set from the tag, creates `sum1-<tag>.fwsc`, `sum1-smk37-{elite,pro,mke}-<tag>.fwsc`, `sum1-<tag>-app.bin`, `fm1_install.py`, `fm1_flash.py`, `sum1-<tag>.tar.gz`, `SHA256SUMS.txt`, publishes to Gitea, mirrors to GitHub, and stages multi-board assets for Cloudflare Pages |

Release notes come from `scripts/publish_gitea_release.py` (and `scripts/publish_github_release.py` for the GitHub mirror): commits since the previous
`v*` tag are grouped into **New Features**, **Improvements** and **Fixes** (Conventional
Commit prefixes such as `feat:` / `fix(scope):` are honoured), followed by a compare link,
the asset list and SHA-256 checksums. Preview locally with
`python3 scripts/publish_gitea_release.py --server-url … --repo … --tag vX.Y.Z --dry-run-notes`.

Repository **variables** (Settings → Actions → Variables) for firmware builds — one of:

- `WL82_DOCKER_IMAGE` — a prebuilt WL82 image (refreshed with the pinned felucca-bsp if stale), or
- `WL82_TOOLCHAIN_URL` + `WL82_SDK_REPO` (+ optional `WL82_SDK_REF`) — build the image in CI.

**Secrets & optional GitHub mirror** (Settings → Actions → Secrets / Variables):

- `RELEASE_TOKEN` (secret, scope `write:repository`) if the built-in `GITHUB_TOKEN` cannot create releases on your Gitea version.
- `GH_MIRROR_REPO` (variable or secret) — target `owner/repo` on GitHub (uses the `GH_` prefix because Gitea reserves `GITHUB_*`).
- `GH_MIRROR_TOKEN` (secret) — GitHub fine-grained PAT with `Contents: Read and write` permission on the mirror repository.

To publish a release:

```sh
git tag v1.0.0
git push origin v1.0.0       # triggers release.yml
```

## Website (`site/` & Cloudflare Pages)

The static project homepage for `https://sum-1.io` lives in [`site/`](../site/)
with zero build step required for hosting.

To regenerate the hardware screen renders (`sim-*.png`), BBS screenshots
(`bbs-*.png`), Open Graph card (`og-card.png`), and staged firmware manifests
(`site/firmware/sum1-*-latest.fwsc` + `latest.json` across built boards):

```sh
python3 scripts/gen_site_assets.py --release-dir build/dist   # full refresh including site/firmware/
python3 scripts/gen_site_assets.py --no-firmware              # refresh screenshots, og-card & cheatsheets only
```

Two deployment options are supported for Cloudflare Pages:

- **Cloudflare Pages Git integration (GitHub mirror):** connect the repository
  with **Build command** left empty, **Build output directory** set to `site`,
  and custom domain `sum-1.io`.
- **Gitea Actions (`.gitea/workflows/pages.yml` and `release.yml`):** automatically
  deploys `site/` via Wrangler on pushes to `main` (and stages the tagged
  `.fwsc` release in `release.yml`) when `CLOUDFLARE_API_TOKEN` and
  `CLOUDFLARE_ACCOUNT_ID` are set (plus optional `CF_PAGES_PROJECT`, defaulting
  to `sum-1`); otherwise the deploy step skips cleanly. GitHub release
  mirroring in `release.yml` likewise skips automatically unless both
  `GH_MIRROR_REPO` and `GH_MIRROR_TOKEN` are configured.

## Repository conventions

- Commit sensibly as you go, using Conventional Commit prefixes (`feat:`, `fix:`,
  `ci:`, `docs:`, `usb-host:` …) so release notes sort themselves.
- Keep portable logic in `src/mix`, `src/ui`, `src/midi`, `src/store`, `src/core`, `src/net`, `src/usb`, `src/debug` with host tests;
  shared WL82 silicon drivers live in `src/platform/wl82/` and board hardware adapters live in `src/platform/boards/{fm1,smk37}/`.
- **Safety rules** for any flash-touching change: never write flash `[0, 0x4000)` or SMK-37 protected calibration ranges (`BTIF` `0x0C0000`, `USRTRIM` `0x0C1000`, `USR` `0x0F4000`),
  keep the 2-failed-boot guard and the USB M-UPGRADE path intact, and check
  `objdump` that `s1_ota_commit_ram` calls nothing outside `.ram_text` before pushing OTA.
- Keep the board product identities (`FM-1_8915`, `SMK-37 Elite_8915`, `SMK-37 Pro_8915`, `MKE-P37_8915`) compatible with M-UPGRADE / WebMIDI / `fm1_flash.py`.
