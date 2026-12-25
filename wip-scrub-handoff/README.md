WIP scratch for the `@scrub` work (remove before any upstream submission).

- `t.ll`: hand-written prototype of the wrapper + `"zero-call-used-regs"="all"` used to check what clang zeroes.
- `stackprobe.h`, `frost_probe.c`: C host that runs an exported function on a private painted stack and scans the dead stack for a needle. Built against a staticlib + header of a FROST port (`blood build frost --release --emit staticlib --emit-header vf.h -o libvf_frost.a`).
- `env.sh`: environment used for builds.
