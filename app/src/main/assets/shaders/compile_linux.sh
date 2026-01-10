#!/bin/bash

glslc -fshader-stage=vert triangle.vert -o triangle.vert.spv
glslc -fshader-stage=frag triangle.frag -o triangle.frag.spv

read -p "Press enter to continue.."