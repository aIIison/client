#!/bin/sh
# Puts the 32-bit C and C++ libraries of Ubuntu 22.04 (glibc 2.35) into a folder, for CI's Linux
# builds: what is built against them starts on every system with that glibc or a newer one, and not
# only on ones as new as the CI's own (docs/releasing.md, "The oldest Linux it runs on"). CMake
# takes the folder from P2SR_SYSROOT (CMakePresets.json).
#
#   sh scripts/linux_sysroot.sh <folder>    needs sudo, apt and an Ubuntu system
set -eu

folder="$1"
sudo apt-get install -y --no-install-recommends mmdebstrap

# only unpacked, nothing in it is installed or run.
sudo mmdebstrap --architectures=i386 --variant=extract --include=libc6-dev,libstdc++-11-dev \
	jammy "$folder" http://azure.archive.ubuntu.com/ubuntu
sudo chown -R "$(id -u):$(id -g)" "$folder"
