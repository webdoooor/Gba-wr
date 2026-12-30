name: Build GBA ROM

on:
  push:
  workflow_dispatch:

jobs:
  build:
    runs-on: ubuntu-latest
    container:
      image: devkitpro/devkitarm:latest
    steps:
      - name: Checkout repository
        uses: actions/checkout@v4

      - name: Fix Makefile Tabs & Compile GBA ROM
        run: |
          sed -i 's/^  ;/\t/g; s/^;/\t/g' Makefile || true
          make

      - name: Upload GBA ROM
        uses: actions/upload-artifact@v4
        with:
          name: war_robots_gba
          path: war_robots_gba.gba
