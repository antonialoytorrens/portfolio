# Portfolio

Personal portfolio of Antoni Aloy Torrens, built as a static, multilingual site
with [**sblg**](https://kristaps.bsd.lv/sblg/) and
[**lowdown**](https://kristaps.bsd.lv/lowdown/), driven by `make`.

## Requirements

| Tool             | Used for                                              |
|------------------|-------------------------------------------------------|
| `clang`          | compiling `bin/build`, `bin/mkarticle` and tests      |
| `llvm`           | `llvm-cov` and `llvm-profdata` (coverage)             |
| `pkg-config`     | locating `libcjson` at compile time                   |
| `libcjson-dev`   | JSON for `i18n/*.json` (`libcjson`)                   |
| `sblg`           | merging article fragments into templates              |
| `lowdown`        | Markdown → (XML-well-formed) HTML                     |
| `make`           | orchestration                                         |
| `mini-httpd`     | `make serve` / `make run` (`mini_httpd`)              |
| `rsync`          | `make rsync`                                          |
| `curl`           | `make update-external` only                           |
| `clang-tidy`     | clang-tidy report for SonarQube                       |
| `cppcheck`       | static analysis report for SonarQube                  |
| `flawfinder`     | security report for SonarQube                         |
| `lcov2cobertura` | package that provides `lcov2xml` (LCOV to Cobertura)  |
| `sonar-scanner`  | upload the reports (`make sonarqube`)                 |
| Unlighthouse     | `make lighthouse` (npm global in `portfolio-ci` image)|
| Chrome/Chromium  | headless browser for Unlighthouse                     |
| `vnu`            | Nu Html Checker (`make validate` / `make vnu-sonar`)          |
| ImageMagick      | `make optimize-images` (raw `media/` to GIF)          |

## Build

Building the site is as straightforward as:

```sh
make
```

Everything is deployed into a `public/` folder, ready for production.

For debugging or checking deployment quality status, specific options exist,
but please use `make help` for more information.
