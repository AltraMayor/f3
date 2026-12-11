#!/bin/bash
# f3-tools-test-macos.sh -- test the F3 tools themselves on macOS.
#
# Checks every switch of f3write, f3read, f3probe, f3brew, and f3fix, the
# MBR/GPT that f3fix writes (read back from the raw disk, CRCs included),
# the rejected input, and the f3brew USB reset.  This is not a drive test;
# see f3-drive-test-macos.sh for that.
#
# DESTROYS ALL DATA on the target disk, which must be a removable or
# external whole disk smaller than 256 GB (FORCE=1 lifts the size limit).
#
# Usage:  sudo scripts/f3-tools-test-macos.sh /dev/diskN [section ...]
#
# Sections: cli list matrix reject rw probe brew destructive retest
# (all of them except retest run by default; destructive and the manual
# reset only run when asked, see below).
#
# Environment:
#   DESTRUCTIVE=1  also run f3probe --destructive
#   MANUAL=1       also run f3brew --reset-type=0; you must unplug and plug
#                  back the card reader when asked
#   LOG=FILE       log file (default: ./f3-tools-test-macos.log)
#   REPO=DIR       repository with the built tools (default: parent of scripts/)
#
# Build first, as your user and not as root:  make && make extra
#
# Examples:
#   sudo scripts/f3-tools-test-macos.sh /dev/diskN
#   sudo DESTRUCTIVE=1 MANUAL=1 scripts/f3-tools-test-macos.sh /dev/diskN
#   sudo scripts/f3-tools-test-macos.sh /dev/diskN matrix reject

set -u

HERE=$(cd "$(dirname "$0")" && pwd)
REPO=${REPO:-$(cd "$HERE/.." && pwd)}
BIN=$REPO/build
LOG=${LOG:-$PWD/f3-tools-test-macos.log}
DESTRUCTIVE=${DESTRUCTIVE:-0}

die() { echo "ERROR: $*" >&2; exit 2; }

[ "$(id -u)" -eq 0 ] || die "run as root: sudo $0 /dev/diskN"
[ $# -ge 1 ] || die "usage: sudo $0 /dev/diskN [section ...]"
DISK=$1; shift
SECTIONS="$*"
case $DISK in
	/dev/disk[0-9]*) ;;
	*) die "target must be a whole disk like /dev/diskN" ;;
esac
case ${DISK#/dev/disk} in
	*[!0-9]*) die "target must be a whole disk like /dev/diskN" ;;
esac
RDISK=/dev/r${DISK#/dev/}

for b in f3write f3read f3probe f3brew f3fix; do
	[ -x "$BIN/$b" ] || die "$BIN/$b is missing; run: make && make extra"
done

# ---- Safety checks ---------------------------------------------------------
INFO=$(diskutil info "$DISK" 2>&1) || die "diskutil cannot find $DISK"
echo "$INFO" | grep -Eq 'Whole: +Yes' || die "$DISK is not a whole disk"
if ! echo "$INFO" | grep -Eq 'Removable Media: +Removable|Device Location: +External'; then
	die "$DISK is neither removable nor external; refusing"
fi
TOTAL=$(echo "$INFO" | sed -n 's/.*exactly \([0-9]*\) 512-Byte-Units.*/\1/p' | head -1)
BS=$(echo "$INFO" | sed -n 's/.*Device Block Size: *\([0-9]*\) Bytes.*/\1/p' | head -1)
[ -n "$TOTAL" ] && [ -n "$BS" ] || die "cannot read the size of $DISK"
if [ "$TOTAL" -gt 536870912 ] && [ "${FORCE:-0}" != 1 ]; then
	die "$DISK is larger than 256 GB; set FORCE=1 to continue"
fi

echo "Target: $DISK ($(echo "$INFO" | sed -n 's/^ *Device \/ Media Name: *//p'))"
echo "Size: $TOTAL sectors of 512 bytes, logical block size $BS"
echo "ALL DATA ON THIS DISK WILL BE ERASED."
printf "Type the disk name (%s) to continue: " "$DISK"
read -r ans
[ "$ans" = "$DISK" ] || die "confirmation does not match"

exec > >(tee "$LOG") 2>&1
echo "Log: $LOG"
echo "Started: $(date)"
echo "macOS: $(sw_vers -productVersion)  DESTRUCTIVE=$DESTRUCTIVE  sections: ${SECTIONS:-all}"

# ---- Harness ---------------------------------------------------------------
PASS=0; FAIL=0; SKIP=0; FAILED=""
OUT=""; RC=0
DID_WRITE=0

NUM=0; TOTAL_N=0; APPROX=""; TSTART=$SECONDS
SEC_NAME=""; SEC_T0=$SECONDS

fmt_time() { # SECONDS
	local s=$1
	if [ "$s" -ge 3600 ]; then
		printf '%dh%02dm%02ds' $((s / 3600)) $((s % 3600 / 60)) $((s % 60))
	else
		printf '%dm%02ds' $((s / 60)) $((s % 60))
	fi
}

# result KIND NAME [REASON]: one numbered line with the time since the last one.
result() {
	local el=$((SECONDS - TSTART))
	NUM=$((NUM+1))
	# The planned total comes from a dry pass; if it was off, say so with "~".
	if [ "$NUM" -gt "$TOTAL_N" ]; then TOTAL_N=$NUM; APPROX="~"; fi
	printf '%-4s  [ %d / %s%d ]  (%s)  %s  %s\n' "$1" "$NUM" "$APPROX" \
		"$TOTAL_N" "$(fmt_time "$el")" "$2" "${3:-}"
	TSTART=$SECONDS
}

pass() { PASS=$((PASS+1)); result PASS "$1"; }
fail() { FAIL=$((FAIL+1)); FAILED="$FAILED
  $1"; result FAIL "$1" "${2:-}"; }
skip() { SKIP=$((SKIP+1)); result SKIP "$1" "${2:-}"; }

# run NAME WANT cmd...    WANT is 0 or nz. Sets OUT and RC.
run() {
	local name=$1 want=$2
	shift 2
	TSTART=$SECONDS
	echo; echo "--- $name"; echo "\$ $*"
	OUT=$("$@" 2>&1); RC=$?
	echo "$OUT"; echo "[exit $RC]"
	if [ "$want" = 0 ]; then
		[ $RC -eq 0 ] || { fail "$name" "expected exit 0, got $RC"; return 1; }
	else
		[ $RC -ne 0 ] || { fail "$name" "expected a nonzero exit"; return 1; }
	fi
	return 0
}

has() { # NAME REGEX: OUT must match
	if echo "$OUT" | grep -Eq -- "$2"; then pass "$1"
	else fail "$1" "output does not match /$2/"; fi
}

hasnot() { # NAME REGEX: OUT must not match
	if echo "$OUT" | grep -Eq -- "$2"; then fail "$1" "output matches /$2/"
	else pass "$1"; fi
}

check() { # NAME WANT REGEX cmd...
	local name=$1 want=$2 pat=$3
	shift 3
	if run "$name" "$want" "$@"; then
		if [ -n "$pat" ]; then has "$name" "$pat"; else pass "$name"; fi
	fi
}

want_section() {
	[ -z "$SECTIONS" ] && return 0
	case " $SECTIONS " in *" $1 "*) return 0 ;; esac
	return 1
}

end_section() {
	[ -n "$SEC_NAME" ] && echo "--- section time: $(fmt_time $((SECONDS - SEC_T0)))  ($SEC_NAME)"
	return 0
}

section() {
	end_section
	echo; echo "=================== $1 ==================="
	SEC_NAME=$1; SEC_T0=$SECONDS; TSTART=$SECONDS
}

unmount() { diskutil unmountDisk force "$DISK" >/dev/null 2>&1; return 0; }

MP=""
mount_part() {
	diskutil mount "${DISK}s1" >/dev/null 2>&1
	MP=$(diskutil info "${DISK}s1" 2>/dev/null | sed -n 's/^ *Mount Point: *//p' | head -1)
	[ -n "$MP" ] && [ -d "$MP" ]
}

# Sector numbers (512-byte units) for the whole-disk partitions.
R=$((BS / 512))
TB=$((TOTAL / R))
ENT=$(( (16384 + BS - 1) / BS ))
FIRST=2048
LAST_MBR=$((TB * R - 1))
LAST_GPT=$(( (TB - 2 - ENT + 1) * R - 1 ))
PART_FIRST=8192
PART_LAST=$((PART_FIRST + 4194304 - 1))		# 2 GB partition

PY=$(command -v python3 || true)
if [ -n "$PY" ] && "$PY" -I -c 'import zlib' >/dev/null 2>&1; then PYOK=1; else PYOK=""; fi

verify() { # LABEL MODE FIRST LAST BOOT FS
	if [ -z "$PYOK" ]; then skip "$1: raw table" "python3 not available"; return; fi
	check "$1: raw table" 0 '^OK' "$PY" -I "$HERE/verify_table.py" \
		"$2" "$RDISK" "$BS" "$TOTAL" "$3" "$4" "$5" "$6"
}

# prep_fat32: fresh full-size MBR/FAT32, mounted at $MP.
prep_fat32() {
	unmount
	DID_WRITE=1
	"$BIN/f3fix" -l "$LAST_MBR" "$RDISK" >/dev/null 2>&1 || return 1
	sleep 2
	mount_part
}

lost_zero() { # NAME  (OUT is f3read output)
	has "$1" 'LOST: 0\.00 Byte'
}

# ---- Sections --------------------------------------------------------------

sec_cli() {
	section "cli: help, usage, version, bad input"
	local c
	for c in f3write f3read f3probe f3brew f3fix; do
		check "$c --help" 0 'Usage' "$BIN/$c" --help
		check "$c --usage" 0 'Usage' "$BIN/$c" --usage
		check "$c -V" 0 '[Ff]3' "$BIN/$c" -V
		check "$c bad option" nz '' "$BIN/$c" --bogus-option
		check "$c no arguments" nz '' "$BIN/$c"
	done
	check "f3write nonexistent path" nz '' "$BIN/f3write" /nonexistent/f3dir
	check "f3read nonexistent path" nz '' "$BIN/f3read" /nonexistent/f3dir
	check "f3probe nonexistent device" nz '' "$BIN/f3probe" /dev/rdisk9999
	check "f3brew nonexistent device" nz '' "$BIN/f3brew" /dev/rdisk9999
	check "f3fix nonexistent device" nz '' "$BIN/f3fix" -l 100 /dev/rdisk9999
}

sec_list() {
	section "f3fix: list types"
	check "f3fix -k lists msdos and gpt" 0 'msdos' "$BIN/f3fix" -k
	has "f3fix -k lists gpt" 'gpt'
	check "f3fix --list-disk-types" 0 'Disk types' "$BIN/f3fix" --list-disk-types
	check "f3fix -s lists fat32 and exfat" 0 'fat32' "$BIN/f3fix" -s
	has "f3fix -s lists exfat" 'exfat'
	check "f3fix -k -s together" 0 'File system types' "$BIN/f3fix" -k -s
}

# matrix_case LABEL DISKTYPE FS BOOT FIRST LAST
matrix_case() {
	local label=$1 dt=$2 fs=$3 boot=$4 first=$5 last=$6
	local mode=mbr scheme=FDisk_partition_scheme bflag=-n fsck=fsck_msdos
	[ "$dt" = gpt ] && { mode=gpt; scheme=GUID_partition_scheme; }
	[ "$boot" = 1 ] && bflag=-b
	[ "$fs" = exfat ] && fsck=fsck_exfat

	unmount
	DID_WRITE=1
	check "$label: f3fix" 0 'successfully fixed' \
		"$BIN/f3fix" -d "$dt" -f "$fs" "$bflag" -a "$first" -l "$last" "$RDISK"
	[ "$RC" -eq 0 ] || return
	sleep 2
	unmount

	check "$label: partition scheme" 0 "$scheme" diskutil list "$DISK"
	verify "$label" "$mode" "$first" "$last" "$boot" "$fs"
	check "$label: $fsck" 0 '' "/sbin/$fsck" -n "${RDISK}s1"

	if [ "${NORW:-0}" = 1 ]; then
		:
	elif mount_part; then
		pass "$label: mounts"
		check "$label: f3write" 0 '' "$BIN/f3write" -p 0 -e 1 "$MP"
		check "$label: f3read" 0 'LOST: 0\.00 Byte' "$BIN/f3read" -p 0 -e 1 "$MP"
		rm -f "$MP"/*.h2w
	else
		fail "$label: mounts" "could not mount ${DISK}s1"
	fi
	unmount
}

sec_matrix() {
	section "f3fix: disk type x file system matrix"
	matrix_case "msdos+fat32 boot"    msdos fat32 1 $FIRST $LAST_MBR
	matrix_case "msdos+exfat noboot"  msdos exfat 0 $FIRST $LAST_MBR
	matrix_case "gpt+fat32 noboot"    gpt   fat32 0 $FIRST $LAST_GPT
	matrix_case "gpt+exfat boot"      gpt   exfat 1 $FIRST $LAST_GPT
	matrix_case "msdos+fat32 2GB part" msdos fat32 0 $PART_FIRST $PART_LAST
	matrix_case "gpt+exfat 2GB part"  gpt   exfat 0 $PART_FIRST $PART_LAST
}

rej() { # NAME REGEX args...   (f3fix must fail)
	local name=$1 pat=$2
	shift 2
	unmount
	check "$name" nz "$pat" "$BIN/f3fix" "$@"
}

sec_reject() {
	section "f3fix: rejected input"
	rej "unsupported disk type"   'not supported' -d ext4 -l 1000000 "$RDISK"
	rej "unsupported fs type"     'not supported' -f ntfs -l 1000000 "$RDISK"
	rej "missing --last-sec"      'required' "$RDISK"
	rej "first-sec after last-sec" 'less or equal' -a 5000 -l 4000 "$RDISK"
	rej "msdos: first sector 0"   'after the MBR' -a 0 -l 1000000 "$RDISK"
	rej "msdos: last past the end" 'beyond the end' -l $((TOTAL + 10)) "$RDISK"
	rej "gpt: first sector 1"     'room for the GPT' -d gpt -a 1 -l 1000000 "$RDISK"
	rej "gpt: last in backup GPT" 'backup GPT' -d gpt -l $((TOTAL - 1)) "$RDISK"
	rej "partition path"          'not a whole disk' -l 1000000 "${RDISK}s1"
	rej "non-disk path"           'not a whole disk' -l 1000000 /tmp/x
	if prep_fat32; then
		check "mounted volume" nz 'mounted' "$BIN/f3fix" -l 1000000 "$RDISK"
	else
		skip "mounted volume" "could not prepare a mounted volume"
	fi
	unmount
}

timed() { # NAME MIN_SECONDS cmd...
	local name=$1 min=$2 t0 el
	shift 2
	t0=$SECONDS
	run "$name" 0 "$@" || return
	el=$((SECONDS - t0))
	echo "[elapsed ${el}s, expected at least ${min}s]"
	if [ "$el" -ge "$min" ]; then pass "$name (took ${el}s)"
	else fail "$name" "finished in ${el}s, rate limit not honoured"; fi
}

sec_rw() {
	section "f3write / f3read"
	if ! prep_fat32; then fail "rw: prepare FAT32 volume"; return; fi
	pass "rw: prepare FAT32 volume at $MP"

	check "f3write -e 2" 0 '' "$BIN/f3write" -p 0 -e 2 "$MP"
	[ -f "$MP/1.h2w" ] && [ -f "$MP/2.h2w" ] && [ ! -f "$MP/3.h2w" ] \
		&& pass "f3write -e 2 created 1.h2w and 2.h2w only" \
		|| fail "f3write -e 2 files" "unexpected file set: $(ls "$MP" | tr '\n' ' ')"

	check "f3write -s 4 -e 5" 0 '' "$BIN/f3write" -p 0 -s 4 -e 5 "$MP"
	[ -f "$MP/4.h2w" ] && [ -f "$MP/5.h2w" ] && [ ! -f "$MP/3.h2w" ] \
		&& pass "f3write -s 4 -e 5 created 4.h2w and 5.h2w only" \
		|| fail "f3write -s 4 -e 5 files" "unexpected file set: $(ls "$MP" | tr '\n' ' ')"

	check "f3read -s 1 -e 2" 0 'LOST: 0\.00 Byte' "$BIN/f3read" -p 0 -s 1 -e 2 "$MP"
	has "f3read -s 1 -e 2 reads 2 GB" 'OK: 2\.00 GB'
	check "f3read -s 4 -e 5" 0 'LOST: 0\.00 Byte' "$BIN/f3read" -p 0 -s 4 -e 5 "$MP"
	check "f3write default progress (-p 1)" 0 '' "$BIN/f3write" -p 1 -s 6 -e 6 "$MP"
	check "f3read default progress (-p 1)" 0 'LOST: 0\.00 Byte' "$BIN/f3read" -p 1 -s 6 -e 6 "$MP"
	rm -f "$MP/6.h2w"

	timed "f3write -w 40000 (1 GB)" 20 "$BIN/f3write" -p 0 -w 40000 -s 6 -e 6 "$MP"
	timed "f3read -r 40000 (1 GB)" 20 "$BIN/f3read" -p 0 -r 40000 -s 6 -e 6 "$MP"

	corrupt_test
	rm -f "$MP"/*.h2w
	unmount
}

# Corrupt 1.h2w behind the file system's back, then re-read it.
# f3read must report the damage and exit with 1.
corrupt_test() {
	unmount; mount_part
	dd if=/dev/urandom of="$MP/1.h2w" bs=512 seek=1000 count=1 conv=notrunc 2>/dev/null
	unmount; mount_part
	check "f3read detects a corrupted file" nz 'Corrupted: 512\.00 Bytes' \
		"$BIN/f3read" -p 0 -s 1 -e 1 "$MP"
	hasnot "f3read reports lost data" 'LOST: 0\.00 Byte'
}

sec_probe() {
	section "f3probe (non-destructive)"
	if ! prep_fat32; then fail "probe: prepare FAT32 volume"; return; fi
	check "probe: write 1 GB" 0 '' "$BIN/f3write" -p 0 -e 1 "$MP"
	unmount

	local opts
	for opts in "" "-l" "-v" "-t" "-p 0" "-r 100000 -w 100000"; do
		# shellcheck disable=SC2086
		check "f3probe ${opts:-(default)}" 0 'real thing' "$BIN/f3probe" $opts "$RDISK"
	done
	unmount		# the previous probe may have left the volume auto-mounted
	check "f3probe on /dev/diskN" 0 'real thing' "$BIN/f3probe" "$DISK"
	check "f3probe on a partition" nz 'partition of disk' "$BIN/f3probe" "${RDISK}s1"

	if mount_part; then
		check "f3probe kept the data" 0 'LOST: 0\.00 Byte' "$BIN/f3read" -p 0 -e 1 "$MP"
		rm -f "$MP"/*.h2w
	else
		fail "f3probe kept the data" "volume does not mount after probing"
	fi
	unmount
}

# macOS auto-mounts the volume again after every run, so unmount first.
brewc() { unmount; sleep 1; check "$@"; }

sec_brew() {
	section "f3brew"
	unmount
	DID_WRITE=1
	local rng="-h 1000 -e 1099"
	# shellcheck disable=SC2086
	{
	# A genuine card has no good region to fix, so there is no f3fix command.
	brewc "f3brew -x" 0 'no good region|f3fix' "$BIN/f3brew" -x $rng -s 2 "$RDISK"
	brewc "f3brew range, reset type 2" 0 '' "$BIN/f3brew" $rng -s 2 "$RDISK"
	brewc "f3brew -R (write only)" 0 '' "$BIN/f3brew" -R $rng -s 2 "$RDISK"
	brewc "f3brew -W (read only)" 0 '' "$BIN/f3brew" -W $rng -s 2 "$RDISK"
	brewc "f3brew -p 0" 0 '' "$BIN/f3brew" -p 0 $rng -s 2 "$RDISK"
	brewc "f3brew -r/-w rate limits" 0 '' "$BIN/f3brew" -r 100000 -w 100000 $rng -s 2 "$RDISK"
	# Automatic USB reset: re-enumerates the card reader, unattended.
	brewc "f3brew --reset-type=1 (automatic USB reset)" 0 'Data OK' "$BIN/f3brew" -s 1 $rng "$RDISK"
	brewc "f3brew --reset-type=1 with a larger range" 0 'Data OK' "$BIN/f3brew" -s 1 -h 1000 -e 1999 "$RDISK"
	unmount; sleep 2
	if diskutil info "$DISK" 2>/dev/null | grep -q "exactly $TOTAL "; then
		pass "card is back as $DISK with the original size after the resets"
	else
		fail "card is back as $DISK" "different name or size; see diskutil list"
	fi
	if [ "${MANUAL:-0}" = 1 ]; then
		echo
		echo ">>> f3brew will ask you to UNPLUG and PLUG BACK the card reader <<<"
		brewc "f3brew --reset-type=0 (manual, you replug)" 0 'Thanks' "$BIN/f3brew" -s 0 $rng "$RDISK"
	else
		skip "f3brew --reset-type=0 (manual)" "set MANUAL=1 and be ready to replug the card"
	fi
	brewc "f3brew on a partition" nz '' "$BIN/f3brew" -s 2 $rng "${RDISK}s1"
	}
}

sec_destructive() {
	section "f3probe -n (destructive)"
	if [ "$DESTRUCTIVE" != 1 ]; then
		skip "f3probe -n" "set DESTRUCTIVE=1 to run it"
		return
	fi
	unmount
	DID_WRITE=1
	check "f3probe -n" 0 'real thing' "$BIN/f3probe" -n "$RDISK"
	unmount; sleep 2	# macOS may mount what the probe left behind
	check "f3fix after f3probe -n" 0 'successfully fixed' "$BIN/f3fix" -l "$LAST_MBR" "$RDISK"
	sleep 2; unmount
	check "fsck_msdos after re-fix" 0 '' /sbin/fsck_msdos -n "${RDISK}s1"
}

sec_retest() {
	section "retest: the cases that failed in the first run"

	# Re-fix with the same geometry, in both directions, no f3write/f3read.
	NORW=1
	matrix_case "same geometry: gpt+fat32"  gpt fat32 0 $FIRST $LAST_GPT
	matrix_case "same geometry: gpt+exfat"  gpt exfat 1 $FIRST $LAST_GPT
	matrix_case "same geometry: gpt+fat32 again" gpt fat32 0 $FIRST $LAST_GPT
	matrix_case "same geometry: msdos+exfat" msdos exfat 0 $FIRST $LAST_MBR
	matrix_case "same geometry: msdos+fat32" msdos fat32 1 $FIRST $LAST_MBR
	NORW=0

	# Corrupted file.
	if prep_fat32; then
		check "retest: write 1 GB" 0 '' "$BIN/f3write" -p 0 -e 1 "$MP"
		corrupt_test
		rm -f "$MP"/*.h2w
		unmount
	else
		fail "retest: prepare FAT32 volume"
	fi

	# f3probe on /dev/diskN, after a probe that left the volume mounted.
	unmount
	check "retest: f3probe on ${RDISK}" 0 'real thing' "$BIN/f3probe" "$RDISK"
	unmount
	check "retest: f3probe on /dev/diskN" 0 'real thing' "$BIN/f3probe" "$DISK"

	unmount
	check "retest: f3brew -x" 0 'no good region|f3fix' \
		"$BIN/f3brew" -x -h 1000 -e 1099 -s 2 "$RDISK"

	sec_destructive
}

restore() {
	[ "$DID_WRITE" = 1 ] || return 0
	section "restore: empty full-size FAT32"
	unmount
	"$BIN/f3fix" -l "$LAST_MBR" "$RDISK" >/dev/null 2>&1 \
		&& echo "card restored" || echo "WARNING: could not restore the card"
}

run_sections() {
	want_section cli         && sec_cli
	want_section list        && sec_list
	want_section matrix      && sec_matrix
	want_section reject      && sec_reject
	want_section rw          && sec_rw
	want_section probe       && sec_probe
	want_section brew        && sec_brew
	want_section destructive && sec_destructive
	# retest runs only when asked for by name.
	case " $SECTIONS " in *" retest "*) sec_retest ;; esac
	return 0
}

# Count the tests without touching the disk: run every section with the
# commands stubbed out.  This runs in a subshell, so nothing leaks out.
dry_count() {
	run() { OUT=""; RC=0; return 0; }
	pass() { NUM=$((NUM+1)); }
	fail() { NUM=$((NUM+1)); }
	skip() { NUM=$((NUM+1)); }
	section() { :; }
	sleep() { :; }
	unmount() { :; }
	mount_part() { MP=/nonexistent-dry; return 0; }
	prep_fat32() { MP=/nonexistent-dry; return 0; }
	MP=/nonexistent-dry
	run_sections
	echo "$NUM"
}
TOTAL_N=$(dry_count 2>/dev/null | tail -1)
case $TOTAL_N in ''|*[!0-9]*) TOTAL_N=0 ;; esac
echo "Tests planned: $TOTAL_N"

START=$SECONDS
run_sections
restore
end_section

echo
echo "=================== SUMMARY ==================="
echo "PASS: $PASS   FAIL: $FAIL   SKIP: $SKIP"
if [ "$FAIL" -gt 0 ]; then
	echo "Failed tests:$FAILED"
fi
echo "Total time: $(fmt_time $((SECONDS - START)))"
echo "Finished: $(date)"
echo "Send me: $LOG"
[ "$FAIL" -eq 0 ]
