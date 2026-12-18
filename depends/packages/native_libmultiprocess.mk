# Unmodified libmultiprocess snapshot from bitcoin/bitcoin PR #37168 (merge commit).
package=native_libmultiprocess
$(package)_version=3b2a701d54e49c72fa555558f7ef0c176a3dc5a7
$(package)_download_path=https://github.com/bitcoin/bitcoin/archive
$(package)_file_name=$($(package)_version).tar.gz
$(package)_sha256_hash=4cf02e9d28fb794d1101b911f78f7f243600843d8b212b11ab3c37ef10412d69
$(package)_dependencies=native_capnp

define $(package)_config_cmds
  $($(package)_cmake) src/ipc/libmultiprocess
endef

define $(package)_build_cmds
  $(MAKE)
endef

define $(package)_stage_cmds
  $(MAKE) DESTDIR=$($(package)_staging_dir) install-bin
endef
