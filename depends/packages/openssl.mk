package=openssl
$(package)_version=3.5.10
$(package)_download_path=https://github.com/openssl/openssl/releases/download/openssl-$($(package)_version)
$(package)_file_name=openssl-$($(package)_version).tar.gz
$(package)_sha256_hash=809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03

# Keep runtime diagnostics independent of the Depends installation directory.
$(package)_runtime_dirs=ENGINESDIR=/usr/lib/engines-3 MODULESDIR=/usr/lib/ossl-modules

define $(package)_config_cmds
  CC="$($(package)_cc)" AR="$($(package)_ar)" RANLIB="$($(package)_ranlib)" \
  CFLAGS="$(filter-out -std=%,$($(package)_cflags)) -std=gnu11 $(filter-out -I$(host_prefix)/include,$($(package)_cppflags)) -fPIC" \
  perl ./Configure linux-$(host_arch) --prefix=$(host_prefix) --libdir=lib --openssldir=/etc/ssl \
    no-shared no-module no-dso no-tests no-apps no-docs
endef

define $(package)_build_cmds
  $(MAKE) $($(package)_runtime_dirs) build_libs
endef

define $(package)_stage_cmds
  $(MAKE) $($(package)_runtime_dirs) DESTDIR=$($(package)_staging_dir) install_dev
endef
