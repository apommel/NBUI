#!/bin/sh

cd "$(dirname "$0")"
./block.elf > ./log.txt 2>&1
