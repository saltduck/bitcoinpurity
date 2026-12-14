# Run from depends/. Use the same pins and cache filenames as qt.mk.
include packages/qt_details.mk

modules := qtbase qttools qttranslations
cmake_inputs := top_cmakelists top_cmake_ecmoptionaladdsubdirectory top_cmake_qttoplevelhelpers
cache_name = $(qt_details_$(1)_file_name)$(if $(filter $(1),$(cmake_inputs)),-$(qt_details_version))
inputs := $(modules) $(cmake_inputs)

.PHONY: archive
archive:
	@set -eu; \
	  work=$$(mktemp -d "$$(dirname "$(ARCHIVE)")/.qt-source.XXXXXXXX"); \
	  trap 'rm -rf "$$work"' EXIT; \
	  mkdir "$$work/inputs"; \
	  $(foreach key,$(inputs),install -m 0644 "$(SOURCES_PATH)/$(call cache_name,$(key))" "$$work/inputs/$(call cache_name,$(key))";) \
	  cd "$$work/inputs"; \
	  printf '%s  %s\n' $(foreach key,$(inputs),'$(qt_details_$(key)_sha256_hash)' '$(call cache_name,$(key))') > "$$work/checksums"; \
	  sha256sum --strict -c "$$work/checksums"; \
	  python3 "$(CURDIR)/../contrib/guix/libexec/write-qt-source-tar.py" "$$work/archive.tar" "$(SOURCE_DATE_EPOCH)" *; \
	  chmod 0644 "$$work/archive.tar"; \
	  mv -f "$$work/archive.tar" "$(ARCHIVE)"
