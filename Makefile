#!/usr/bin/make -f

ifneq (,$(wildcard ./.env))
include .env
export
endif

ifeq ($(origin CC),default)
CC = clang
endif
LLVM_COV       ?= llvm-cov
LLVM_PROFDATA  ?= llvm-profdata
CLANG_TIDY     ?= clang-tidy
CPPCHECK       ?= cppcheck
FLAWFINDER     ?= flawfinder
LCOV2COBERTURA ?= lcov2xml
SONAR_SCANNER  ?= sonar-scanner
MINI_HTTPD     ?= mini_httpd
HOST           ?= $(or $(SERVE_HOST),127.0.0.1)
PORT           ?= $(or $(SERVE_PORT),8080)
LH_BIN         ?= unlighthouse
CFLAGS   ?= -std=c99 -Wall -Wextra -pedantic
CPPFLAGS ?= -D_POSIX_C_SOURCE=200809L
CJSON_CFLAGS := $(shell pkg-config --cflags libcjson 2>/dev/null)
CJSON_LIBS   := $(shell pkg-config --libs libcjson 2>/dev/null)
INCLUDES  = -Itools -Iexternal/stb -Iexternal/unity $(CJSON_CFLAGS)

TEST_CFLAGS  = $(CPPFLAGS) $(INCLUDES) $(CFLAGS) -g -O0 -DCOVERAGE \
	-fprofile-instr-generate -fcoverage-mapping
TEST_LDFLAGS = -fprofile-instr-generate

PUBLIC_DIR ?= public
WORK_DIR   ?= .work
BUILD_DIR   = build
OBJ_DIR     = $(BUILD_DIR)/obj
REPORT_DIR  = $(BUILD_DIR)/report
PROF_DIR    = $(BUILD_DIR)/prof
COMPILE_DB  = $(BUILD_DIR)/compile_commands.json
LH_DIR      = $(REPORT_DIR)/lh

C_SRC = tools/build.c tools/mkarticle.c tools/lhtosonar.c tools/vnutosonar.c \
	tools/util.c tools/kv.c tools/fs.c tools/proc.c
C_OBJ = $(patsubst tools/%.c,$(OBJ_DIR)/%.o,$(C_SRC))

UNITY = external/unity/unity.c
UTIL  = tools/util.c tools/kv.c tools/fs.c tools/proc.c
COV_BINS = bin/build-cov bin/mkarticle-cov
TEST_BINS = bin/test_json bin/test_subst bin/test_mkarticle bin/test_date bin/test_linkify \
	bin/test_fs bin/test_proc bin/test_cli

SRCLANG ?= ca

IMG_SRC    ?= media
IMG_DST    ?= assets/img
IMG_SIZE   ?= 400
IMG_COLORS ?= 256
MAGICK     ?= magick

IMG_SOURCES := $(shell find $(IMG_SRC) -type f \
	\( -iname '*.jpg' -o -iname '*.jpeg' -o -iname '*.png' \) 2>/dev/null)
OPTIMIZED_IMGS := $(foreach s,$(IMG_SOURCES),$(IMG_DST)/$(patsubst $(IMG_SRC)/%,%,$(basename $(s))).gif)

.PHONY: all assets build-one clean serve run rsync help test update-external \
	docker-build dockershell sonarqube coverage scan-cppcheck scan-clang-tidy \
	scan-flawfinder scan-sonar lighthouse lighthouse-ci lh-sonar \
	validate vnu-sonar optimize-images

VNU_JAR ?= /usr/local/share/vnu/vnu.jar
JAVA    ?= java

all: bin/build bin/mkarticle
	./bin/build all

assets: bin/build
	./bin/build assets

build-one: bin/build bin/mkarticle
	./bin/build build-one

clean:
	rm -rf $(PUBLIC_DIR) $(WORK_DIR) $(BUILD_DIR)
	rm -f bin/build bin/mkarticle bin/lhtosonar bin/vnutosonar \
		$(TEST_BINS) $(COV_BINS)

serve: bin/build bin/mkarticle
	./bin/build serve

# mini_httpd calls setsid() even with -D, so Ctrl+C never reaches it.
# Keep a shell in the terminal process group and forward INT/TERM by pid.
run:
	@echo "==> Serving $(PUBLIC_DIR)/ at http://$(HOST):$(PORT)/ (Ctrl+C to stop)"
	@$(MINI_HTTPD) -D -h $(HOST) -p $(PORT) -d $(PUBLIC_DIR) & \
	pid=$$!; \
	trap 'kill -TERM $$pid 2>/dev/null; wait $$pid 2>/dev/null; exit 130' INT TERM; \
	wait $$pid

rsync: bin/build bin/mkarticle
	./bin/build rsync

help: bin/build
	./bin/build help
	@echo "make test             unit tests"
	@echo "make coverage         Cobertura XML for SonarQube"
	@echo "make scan-sonar       cppcheck, clang-tidy, flawfinder"
	@echo "make run              serve public/ with mini_httpd (HOST/PORT)"
	@echo "make lighthouse       Unlighthouse crawl (ephemeral port)"
	@echo "make lighthouse-ci    Unlighthouse crawl in CI mode (for sonarqube)"
	@echo "make validate         W3C Nu Html Checker (vnu) on public/"
	@echo "make vnu-sonar        validate soft + Sonar external issues"
	@echo "make sonarqube        cxx reports, coverage, lighthouse, vnu, sonar-scanner"
	@echo "make update-external  refresh external dependencies"
	@echo "make docker-build     build portfolio-ci image"
	@echo "make dockershell      shell in portfolio-ci container"
	@echo "make optimize-images  media/ → assets/img/ GIF (missing only)"

docker-build:
	docker compose build

test: $(TEST_BINS) $(COV_BINS) | $(PROF_DIR)
	rm -f $(PROF_DIR)/*.profraw
	@for bin in $(TEST_BINS); do \
		LLVM_PROFILE_FILE="$(CURDIR)/$(PROF_DIR)/$$(basename $$bin)-%p.profraw" $$bin || exit 1; \
	done

update-external:
	sh tools/update.sh

dockershell:
	docker compose run --service-ports --rm portfolio-ci /bin/bash

coverage: test | $(REPORT_DIR)
	$(LLVM_PROFDATA) merge -sparse \
		$(PROF_DIR)/*.profraw \
		-o $(PROF_DIR)/coverage.profdata
	$(LLVM_COV) export \
		-format=lcov \
		-instr-profile=$(PROF_DIR)/coverage.profdata \
		$(addprefix -object=,$(TEST_BINS) $(COV_BINS)) \
		> $(REPORT_DIR)/coverage.lcov
	$(LCOV2COBERTURA) -b $(CURDIR) \
		-e '^external' \
		-o $(REPORT_DIR)/coverage.xml \
		$(REPORT_DIR)/coverage.lcov

scan-cppcheck: $(COMPILE_DB) | $(REPORT_DIR)
	$(CPPCHECK) --project=$(COMPILE_DB) --enable=all --inline-suppr \
		--xml --xml-version=2 --suppress=missingIncludeSystem \
		--suppress=checkersReport \
		--suppress='*:external/*' \
		--check-level=exhaustive \
		--quiet --checkers-report=$(REPORT_DIR)/cppcheck-checkers-report.txt \
		> $(REPORT_DIR)/cppcheck-report.xml 2>&1

scan-clang-tidy: $(COMPILE_DB) | $(REPORT_DIR)
	$(CLANG_TIDY) -p $(BUILD_DIR) --quiet \
		--header-filter='(.*/)?tools/.*' \
		--extra-arg=-Qunused-arguments \
		$(C_SRC) > $(REPORT_DIR)/clang-tidy-report.txt 2>&1

scan-flawfinder: | $(REPORT_DIR)
	$(FLAWFINDER) --columns --dataonly $(C_SRC) \
		> $(REPORT_DIR)/flawfinder-report.txt

scan-sonar: scan-cppcheck scan-clang-tidy scan-flawfinder

# NOTE: no PWA scan. Ephemeral port = 8080 + (0..999).
RANDOM_SUFFIX := $(shell bash -c 'echo $$RANDOM')
LH_PORT       := $(shell bash -c 'echo $$((8080 + $(RANDOM_SUFFIX) % 1000))')

lighthouse: all
	rm -rf $(LH_DIR) && mkdir -p $(LH_DIR)/desktop $(LH_DIR)/mobile
	@set -e; \
	$(MINI_HTTPD) -D -h $(HOST) -p $(LH_PORT) -d $(PUBLIC_DIR) & \
	LH_PID=$$!; \
	trap 'kill $$LH_PID 2>/dev/null' EXIT; \
	sleep 0.2; \
	$(LH_CI_ENV) $(LH_BIN) \
		--site "http://$(HOST):$(LH_PORT)/$(SRCLANG)/" \
		--desktop \
		--no-cache \
		--build-static \
		--config-file unlighthouse.config.mjs \
		--output-path "$(LH_DIR)/desktop" \
		--reporter jsonExpanded; \
	$(LH_CI_ENV) $(LH_BIN) \
		--site "http://$(HOST):$(LH_PORT)/$(SRCLANG)/" \
		--mobile \
		--no-cache \
		--build-static \
		--config-file unlighthouse.config.mjs \
		--output-path "$(LH_DIR)/mobile" \
		--reporter jsonExpanded

lighthouse-ci: LH_CI_ENV := CI=true
lighthouse-ci: LH_BIN := unlighthouse-ci
lighthouse-ci: lighthouse

# I have considered writing a SonarQube plugin for Lighthouse
# but I think the software is not prepared for non-source code files.
# See: https://community.sonarsource.com/t/how-to-add-measure-on-a-virtual-resource/58304
lh-sonar: lighthouse-ci bin/lhtosonar
	./bin/lhtosonar

validate: all bin/vnutosonar | $(REPORT_DIR)
	@test -f "$(VNU_JAR)" || { echo "missing $(VNU_JAR); use make dockershell or set VNU_JAR" >&2; exit 1; }
	$(JAVA) -jar "$(VNU_JAR)" --skip-non-html --stdout --format json --exit-zero-always \
		$(PUBLIC_DIR) > $(REPORT_DIR)/vnu.json
	./bin/vnutosonar

vnu-sonar: all bin/vnutosonar | $(REPORT_DIR)
	@test -f "$(VNU_JAR)" || { echo "missing $(VNU_JAR); use make dockershell or set VNU_JAR" >&2; exit 1; }
	$(JAVA) -jar "$(VNU_JAR)" --skip-non-html --stdout --format json --exit-zero-always \
		$(PUBLIC_DIR) > $(REPORT_DIR)/vnu.json
	./bin/vnutosonar --soft

sonarqube: scan-sonar coverage lh-sonar vnu-sonar
	$(SONAR_SCANNER) \
		-Dsonar.host.url=$(SONAR_HOST_URL) \
		-Dsonar.token=$(SONAR_TOKEN) \
		-Dsonar.projectKey=$(SONAR_PROJECT_KEY) \
		-Dsonar.cxx.includeDirectories=tools,external/stb,/usr/include,/usr/include/x86_64-linux-gnu,$$($(CC) -print-resource-dir)/include

optimize-images: $(OPTIMIZED_IMGS)

$(IMG_DST)/%.gif: | $(IMG_SRC)/%.jpg
	@mkdir -p $(dir $@)
	$(MAGICK) $| -resize $(IMG_SIZE)x$(IMG_SIZE) -strip -colors $(IMG_COLORS) $@

$(IMG_DST)/%.gif: | $(IMG_SRC)/%.jpeg
	@mkdir -p $(dir $@)
	$(MAGICK) $| -resize $(IMG_SIZE)x$(IMG_SIZE) -strip -colors $(IMG_COLORS) $@

$(IMG_DST)/%.gif: | $(IMG_SRC)/%.png
	@mkdir -p $(dir $@)
	$(MAGICK) $| -resize $(IMG_SIZE)x$(IMG_SIZE) -strip -colors $(IMG_COLORS) $@

bin $(WORK_DIR) $(OBJ_DIR) $(REPORT_DIR) $(PROF_DIR):
	mkdir -p $@

$(COMPILE_DB): $(C_OBJ)
	@sed -e '1s/^/[/' -e '$$s/,$$/]/' $(C_OBJ:%.o=%.o.json) > $@

$(OBJ_DIR)/%.o: tools/%.c tools/util.h | $(OBJ_DIR)
	$(CC) $(CPPFLAGS) $(INCLUDES) $(CFLAGS) -MJ $@.json -c -o $@ $<

LIB_OBJ = $(OBJ_DIR)/util.o $(OBJ_DIR)/kv.o $(OBJ_DIR)/fs.o $(OBJ_DIR)/proc.o

bin/build: $(OBJ_DIR)/build.o $(LIB_OBJ) | bin
	$(CC) -o $@ $^ $(CJSON_LIBS)

bin/mkarticle: $(OBJ_DIR)/mkarticle.o $(LIB_OBJ) | bin
	$(CC) -o $@ $^ $(CJSON_LIBS)

bin/lhtosonar: $(OBJ_DIR)/lhtosonar.o $(LIB_OBJ) | bin
	$(CC) -o $@ $^ $(CJSON_LIBS)

bin/vnutosonar: $(OBJ_DIR)/vnutosonar.o $(LIB_OBJ) | bin
	$(CC) -o $@ $^ $(CJSON_LIBS)

bin/test_%: tests/test_%.c $(UTIL) tools/util.h $(UNITY) | bin
	$(CC) $(TEST_CFLAGS) $(TEST_LDFLAGS) -o $@ tests/test_$*.c $(UTIL) $(UNITY) $(CJSON_LIBS)

bin/build-cov: tools/build.c $(UTIL) tools/util.h | bin
	$(CC) $(TEST_CFLAGS) $(TEST_LDFLAGS) -o $@ tools/build.c $(UTIL) $(CJSON_LIBS)

bin/mkarticle-cov: tools/mkarticle.c $(UTIL) tools/util.h | bin
	$(CC) $(TEST_CFLAGS) $(TEST_LDFLAGS) -o $@ tools/mkarticle.c $(UTIL) $(CJSON_LIBS)
