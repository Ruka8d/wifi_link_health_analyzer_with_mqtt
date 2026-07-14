# Top-level build file for the ESP-IDF project.
# Requires ESP-IDF v5.x. Build with:  idf.py set-target esp32 && idf.py build
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(rt_network_analyzer)
