# Shared compiler settings; source this, with TREE (prepared tree) and
# TOOLCHAIN (Retro68 m68k toolchain) set.
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)
export PATH="$TOOLCHAIN/bin:$PATH"

# The tree was written for CodeWarrior: __option() is faked (the two options
# jri_md.h insists on are on, the rest off), __declspec is dropped, dprintf
# clashes with POSIX, and -std=gnu89 avoids C23 keywords (bool) and
# implicit-declaration errors.
NS_DEFS=(-include time.h '-D__option(x)=__option_##x' -D__option_enumsalwaysint=1
	-D__option_fourbyteints=1 -D__option_bool=0 '-D__declspec(x)=' -Ddprintf=moz_dprintf
	-DXP_MAC -DDEBUG -DMAC_NSPR_STANDALONE -std=gnu89 -w)

NS_INC=(-I"$HERE/shims" -I"$TREE/include" -I"$TREE/nsstd" -I"$TREE/sun-java/stubs/include"
	-I"$TREE/jpeg" -I"$TREE/nsprpub/pr/include" -I"$TREE/nsprpub/pr/include/md"
	-I"$TREE/nsprpub/pr/include/private" -I"$TREE/nsprpub/pr/include/obsolete"
	-I"$TREE/nsprpub/pr/src/md/mac" -I"$TREE/nsprpub/pr/src" -I"$TREE/nsprpub/lib/ds"
	-I"$TREE/nsprpub/lib/libc/include" -I"$TREE/nsprpub/lib/msgc/include"
	-I"$TREE/nsprpub/lib/macmem")
