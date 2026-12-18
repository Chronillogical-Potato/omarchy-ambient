#!/usr/bin/env python3
"""An HTML scene as a live background or screensaver: see scene_host.py.

Python compiles the script it is given on every start (some 15 ms for the
host on a 2015 MacBook Pro) and keeps compiled code only for modules, so the
host lives in scene_host.py and this runs its cached code in its own
namespace: `python3 host.py ...` and loading host.py as a module behave as
if the whole host were here.
"""
import importlib.machinery
import os

_HOST = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'scene_host.py')
exec(importlib.machinery.SourceFileLoader('scene_host', _HOST).get_code('scene_host'), globals())
