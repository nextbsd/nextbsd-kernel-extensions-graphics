#!/bin/sh
# gen-vmwgfx-personalities.sh — emit the IOKitPersonalities block for
# VMwareGraphics from vmwgfx's own pci_device_id table.
#
#   usage: gen-vmwgfx-personalities.sh <vmwgfx_drv.c> <vmwgfx_drv.h> \
#              <vmwgfx_freebsd.h> <bundle-id> <IOClass>
#
# Parses the table rather than hardcoding, as the other generators do. The
# difference from vboxvideo is that vmw_pci_id_list[] names its ids with
# macros instead of literals:
#
#   { PCI_DEVICE(PCI_VENDOR_ID_VMWARE, VMWGFX_PCI_ID_SVGA2) },
#   { PCI_DEVICE(PCI_VENDOR_ID_VMWARE, VMWGFX_PCI_ID_SVGA3) },
#
# so each name is looked up in the driver header (the device ids) and in the
# glue header (the vendor id, which LinuxKPI's pci_ids.h does not carry).
#
#   15ad:0405 -> 0x040515ad   SVGA II  (VirtualBox VMSVGA, VMware on x86)
#   15ad:0406 -> 0x040615ad   SVGA3    (arm64 guests: MMIO registers)
#
# Both ids go into the kext on both architectures: which one a machine shows
# is the hypervisor's choice, and a personality for a device that is not there
# never fires.
set -eu

USAGE='usage: gen-vmwgfx-personalities.sh <vmwgfx_drv.c> <vmwgfx_drv.h> <vmwgfx_freebsd.h> <bundle-id> <IOClass>'
SRC=${1:?$USAGE}
HDR=${2:?$USAGE}
GLUE=${3:?$USAGE}
BUNDLE_ID=${4:?missing bundle id}
IOCLASS=${5:?missing IOClass}

for f in "$SRC" "$HDR" "$GLUE"; do
	[ -f "$f" ] || { echo "gen-vmwgfx-personalities: no such file: $f" >&2; exit 1; }
done

# Resolve a macro name (or pass a hex literal through) to its hex value.
resolve() {
	case "$1" in
	0[xX]*) echo "$1"; return 0 ;;
	esac
	v=$(awk -v n="$1" '$1 == "#define" && $2 == n && $3 ~ /^0[xX][0-9a-fA-F]+$/ { print $3; exit }' "$HDR" "$GLUE")
	[ -n "$v" ] || { echo "gen-vmwgfx-personalities: cannot resolve $1" >&2; return 1; }
	echo "$v"
}

# The two arguments of every PCI_DEVICE() in the table, as written. awk only
# extracts strings; the shell does the arithmetic (no strtonum() in mawk or
# BSD awk).
NAMES=$(awk '
	/vmw_pci_id_list\[\] *= *\{/ { in_tbl = 1; next }
	in_tbl && /^};/              { exit }
	in_tbl && match($0, /PCI_DEVICE\([^)]*\)/) {
		s = substr($0, RSTART + 11, RLENGTH - 12)
		gsub(/[ \t]/, "", s)
		n = split(s, a, ",")
		if (n == 2) print a[1] " " a[2]
	}
' "$SRC")

MATCH=""
OLDIFS=$IFS
IFS='
'
for line in $NAMES; do
	IFS=$OLDIFS
	set -- $line
	v=$(resolve "$1")
	d=$(resolve "$2")
	MATCH="$MATCH $(printf '0x%04x%04x' "$((d))" "$((v))")"
	IFS='
'
done
IFS=$OLDIFS
MATCH=$(printf '%s\n' $MATCH | sort -u | tr '\n' ' ' | sed 's/ *$//')

[ -n "$MATCH" ] || { echo "gen-vmwgfx-personalities: no ids parsed from $SRC" >&2; exit 1; }
for want in 0x040515ad 0x040615ad; do
	case " $MATCH " in
	*" $want "*) ;;
	*) echo "gen-vmwgfx-personalities: id $want missing — table parse broke" >&2; exit 1 ;;
	esac
done

cat <<PLIST
	<key>IOKitPersonalities</key>
	<dict>
		<key>${IOCLASS}</key>
		<dict>
			<key>CFBundleIdentifier</key>
			<string>${BUNDLE_ID}</string>
			<key>IOClass</key>
			<string>${IOCLASS}</string>
			<key>IOProviderClass</key>
			<string>IOPCIDevice</string>
			<key>IOPCIPrimaryMatch</key>
			<string>${MATCH}</string>
			<key>IOProbeScore</key>
			<integer>10000</integer>
		</dict>
	</dict>
PLIST

N=$(printf '%s\n' $MATCH | wc -l | tr -d ' ')
echo "gen-vmwgfx-personalities: ${N} device id(s) from $(basename "$SRC"): ${MATCH}" >&2
