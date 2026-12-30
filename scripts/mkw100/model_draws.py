#!/usr/bin/env python3
"""Sorts the file of MKW100_TRACE_MODELS (runtime/src/hle/gx/gx_dl.cpp): which shapes are drawn more than once in a race frame.

model_draws.py <file> [name part ...]   without names: every shape with 2 to 12 draws in a frame; with names: every draw of these models
"""
import collections
import sys

names = sys.argv[2:]
frames = collections.defaultdict(lambda: collections.defaultdict(list))
with open(sys.argv[1], encoding="utf-8", errors="replace") as file:
    for line in file:
        parts = line.split()
        if len(parts) != 13:
            continue
        frames[int(parts[0])][(parts[1], parts[2])].append(parts[3:])
for frame, shapes in sorted(frames.items()):
    print(f"== race frame {frame}: {len(shapes)} shapes, {sum(map(len, shapes.values()))} draws")
    for (model, shape), draws in sorted(shapes.items()):
        if names and not any(n in model for n in names):
            continue
        if not names and not 2 <= len(draws) <= 12:
            continue
        apart = "" if len({d[1] for d in draws}) == len(draws) else ", some with the same bones"
        print(f"  {model} {shape}: {len(draws)} draws{apart}")
        for buffer, bones, matrix, texture, *callers in draws:
            print(f"      bones {buffer} {bones}  {matrix}  texture {texture}  from {' '.join(callers)}")
