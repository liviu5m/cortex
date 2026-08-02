#!/bin/bash
set -e

echo "Compiling..."
g++ -std=c++17 src/main.cpp src/storage/disk_manager.cpp src/storage/page_slots.cpp -o main

echo "Running..."
./main
