cmake_minimum_required(VERSION 3.25)
project(booster_example C)
include(../../../native/mod-sdk/cmake/HellForgeMod.cmake)
hellforge_add_mod(booster_example src/boosters.c)
