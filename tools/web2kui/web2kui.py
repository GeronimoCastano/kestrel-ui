#!/usr/bin/env python3
"""Convert a declared HTML/CSS subset into a native Kestrel view.

This is a build step. It never ships a browser, an HTML parser, a CSS engine or
a JavaScript engine. Unsupported constructs are written to REPORT.md with file
and line; the converter never drops one silently.
"""

from __future__ import annotations

import argparse
import base64
import functools
import hashlib
import html
import io
import itertools
import json
import math
import os
import re
import shutil
import struct
import sys
from dataclasses import dataclass, field, replace
from html.parser import HTMLParser
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from css_paint import (paint_conic_png, paint_repeating_png, paint_svg,
                       has_explicit_stop_positions, _layers as paint_layers, _stops as paint_stops,
                       _split as paint_split, _centre as paint_centre)
try:
    from PIL import Image, ImageChops, ImageFont, ImageOps
except Exception:
    Image = None
    ImageChops = None
    ImageFont = None
    ImageOps = None
# Colour management is a separate import, so a Pillow build without littlecms2 keeps the rest working.
try:
    from PIL import ImageCms
except Exception:
    ImageCms = None

ROOT = Path(__file__).resolve().parents[2]

VOID_TAGS = {"area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "source", "track", "wbr"}
SKIP_TAGS = {"head", "script", "style", "title", "meta", "link"}
# Text inside these tags is code or CSS, so it never becomes page text.
RAW_TEXT_TAGS = {"script", "style"}
CONTAINER_TAGS = {"div", "section", "main", "header", "footer", "nav", "aside", "article", "form", "dialog", "ul", "ol", "tbody", "thead", "table", "body", "label"}
ROW_TAGS = {"tr"}
# The browser's default heading sizes, as em multiples of the parent's font size, and the default
# margins of each heading, as em multiples of its own size (HTML rendering rules).
HEADING_SIZE_EM = {"h1": 2.0, "h2": 1.5, "h3": 1.17, "h4": 1.0, "h5": 0.83, "h6": 0.67}
HEADING_MARGIN_EM = {"h1": 0.67, "h2": 0.83, "h3": 1.0, "h4": 1.33, "h5": 1.67, "h6": 2.33}
MARGIN_PROPERTIES = {
    "top": ("margin", "margin-top", "margin-block", "margin-block-start"),
    "bottom": ("margin", "margin-bottom", "margin-block", "margin-block-end"),
    "left": ("margin", "margin-left", "margin-inline", "margin-inline-start"),
    "right": ("margin", "margin-right", "margin-inline", "margin-inline-end"),
}
INLINE_TEXT = {"span", "strong", "em", "code", "b", "i", "small", "kbd",
               "u", "s", "del", "ins", "mark", "sub", "sup", "abbr", "q", "cite", "dfn", "samp", "var", "bdi", "bdo"}
# Block-text elements whose run carries their links: a link inside them joins the run as text.
TEXT_RUN_TAGS = {"p", "h1", "h2", "h3", "h4", "h5", "h6", "pre", "td", "th"}
# Plain block containers whose inline content (text, spans, links, line breaks) lays out as one paragraph.
INLINE_FLOW_TAGS = {"div", "section", "article", "main", "header", "footer", "aside", "nav"}
# Elements the converter draws as a column (or not at all) because no native node exists for them.
OUTSIDE_CONTAINER_TAGS = {"address", "blockquote", "figcaption", "figure", "fieldset", "legend", "details",
                          "summary", "option", "optgroup", "select", "datalist", "dl", "dt", "dd", "menu",
                          "hgroup", "search", "picture", "progress", "meter"}
# The mark of a checked checkbox. Disclosure and select arrows are drawn as shapes; see chevron.
CHECK_MARK = "✓"
# Browser defaults for form controls that the page's CSS does not style: the border, the
# paper of an unchecked control, and the accent of a checked one.
CONTROL_BORDER = 0x767676FF
CONTROL_PAPER = 0xFFFFFFFF
CONTROL_ACCENT = 0x0075FFFF
# The unfilled part of a range track, and the filled part when the slider is disabled.
CONTROL_TRACK = 0xC7C7C7FF
CONTROL_DISABLED = 0x9F9F9FFF
# A horizontal range input without a CSS width is 129 px wide in Chromium. Its thumb is 16 px across,
# so its centre stays 8 px from each end of the track.
RANGE_WIDTH = 129.0
RANGE_THUMB = 16.0
RANGE_BAR = 4.0


@dataclass
class Element:
    tag: str
    attrs: dict[str, str]
    line: int
    parent: "Element | None" = None
    children: list["Element | str"] = field(default_factory=list)

    def attr(self, name: str) -> str:
        return self.attrs.get(name, "")

    def classes(self) -> set[str]:
        return set(self.attr("class").split())


class TreeParser(HTMLParser):
    def __init__(self) -> None:
        super().__init__(convert_charrefs=True)
        self.root = Element("document", {}, 0)
        self.stack = [self.root]
        self.text_buffer: list[str] = []
        self.raw_tag: str | None = None
        self.inline_scripts: list[int] = []
        # Stylesheets in document order: ("style", text, line) or ("link", href, line).
        self.stylesheets: list[tuple[str, str, int]] = []
        self.style_chunks: list[str] = []

    def flush_text(self) -> None:
        if not self.text_buffer:
            return
        text = "".join(self.text_buffer)
        self.text_buffer.clear()
        if text:
            self.stack[-1].children.append(text)

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        self.flush_text()
        if tag == "link":
            values = {k: (v or "") for k, v in attrs}
            if "stylesheet" in values.get("rel", "").lower().split() and values.get("href"):
                self.stylesheets.append(("link", values["href"], self.getpos()[0]))
        if tag in SKIP_TAGS:
            if tag in RAW_TEXT_TAGS:
                self.raw_tag = tag
                self.style_chunks = []
                if tag == "script" and not any(name == "src" for name, _ in attrs):
                    self.inline_scripts.append(self.getpos()[0])
            return
        parent = self.stack[-1]
        element = Element(tag, {k: (v or "") for k, v in attrs}, self.getpos()[0], parent)
        parent.children.append(element)
        if tag not in VOID_TAGS:
            self.stack.append(element)

    def handle_endtag(self, tag: str) -> None:
        self.flush_text()
        if self.raw_tag is not None:
            if tag == self.raw_tag:
                if tag == "style":
                    self.stylesheets.append(("style", "".join(self.style_chunks), self.getpos()[0]))
                self.raw_tag = None
            return
        for index in range(len(self.stack) - 1, 0, -1):
            if self.stack[index].tag == tag:
                del self.stack[index:]
                break

    def handle_data(self, data: str) -> None:
        if self.raw_tag is not None:
            if self.raw_tag == "style":
                self.style_chunks.append(data)
            return
        self.text_buffer.append(data)

    def close(self) -> None:
        super().close()
        self.flush_text()


@dataclass
class Rule:
    selector: str
    declarations: list[tuple[str, str, int]]
    specificity: tuple[int, int, int]
    order: int
    media_max: int | None = None
    media_min: int | None = None
    layer: int = -1


@dataclass
class Style:
    values: dict[str, str] = field(default_factory=dict)
    origins: dict[str, tuple[str, int]] = field(default_factory=dict)

    def get(self, name: str, default: str = "") -> str:
        value = self.values.get(name, default)
        if name == "display":
            # Inline grid and inline flex lay out their children like the block forms.
            return {"inline-grid": "grid", "inline-flex": "flex"}.get(value, value)
        return value


@dataclass
class FloatFlow:
    """Vertical flow inside one block container, used to place floats and wrap text.

    `edge` is the bottom border edge of the last in-flow child and `margin` its bottom
    margin, both in content coordinates.  The next in-flow child starts at their sum
    plus its own top margin, the way the engine stacks blocks.  `known` turns False once
    an in-flow child has no declared height, since later siblings can no longer be
    placed.  `floats` holds each placed float as (side, inset, margin-box width,
    margin-box bottom).
    """
    edge: float = 0.0
    margin: float = 0.0
    known: bool = True
    floats: list[tuple[str, float, float, float]] = field(default_factory=list)


def store_declared(style: Style, prop: str, value: str, origin: str, line: int) -> None:
    style.values[prop] = value
    style.origins[prop] = (origin, line)


def kes_double(value: float) -> str:
    """Format a Kestrel `double` literal: whole numbers keep a decimal point."""
    text = f"{value:.6g}"
    if not any(ch in text for ch in ".eEnN"):
        text += ".0"
    return text


def set_named_arg(args: list[str], name: str, value: str) -> None:
    """Append `name = value`, dropping an earlier argument with the same name."""
    args[:] = [arg for arg in args if not arg.startswith(f"{name} = ")]
    args.append(f"{name} = {value}")


def strip_comments(text: str) -> str:
    return re.sub(r"/\*.*?\*/", lambda match: re.sub(r"[^\n]", " ", match.group()), text, flags=re.S)


def line_at(text: str, offset: int) -> int:
    return text.count("\n", 0, offset) + 1


IMPORTANT_SUFFIX = "\x00!important"


def split_important(value: str) -> tuple[str, bool]:
    match = re.search(r"\s*!important\s*$", value, re.IGNORECASE)
    if match:
        return value[:match.start()].rstrip(), True
    return value, False


def split_declarations(block: str, base_line: int) -> list[tuple[str, str, int]]:
    declarations: list[tuple[str, str, int]] = []
    offset = 0
    for part in block.split(";"):
        if ":" in part:
            name, value = part.split(":", 1)
            line = base_line + block.count("\n", 0, offset + len(part) - len(part.lstrip()))
            name, value = name.strip().lower(), value.strip()
            if name and value:
                clean, important = split_important(value)
                declarations.append((name, clean + (IMPORTANT_SUFFIX if important else ""), line))
        offset += len(part) + 1
    return declarations


ANIMATION_PROPERTIES = {
    "animation", "animation-name", "animation-duration", "animation-delay",
    "animation-iteration-count", "animation-timing-function", "animation-direction",
    "animation-fill-mode", "animation-play-state",
}
EASING_NAMES = {"linear": 0, "ease": 4, "ease-out": 6, "ease-in": 5, "ease-in-out": 7}
ANIMATED_PROPERTIES = (("opacity", 29), ("width", 1), ("height", 2))
COLOR_ANIMATED_PROPERTIES = (("background-color", 40), ("color", 41), ("border-color", 42),
                             ("border-left-color", 82), ("border-top-color", 83),
                             ("border-right-color", 84), ("border-bottom-color", 85))
# Engine flags for animation-direction and animation-fill-mode (KUI_DIRECTION_*, KUI_FILL_* in kui.h).
ANIMATION_DIRECTION_FLAGS = {"normal": 0, "reverse": 1, "alternate": 2, "alternate-reverse": 3}
ANIMATION_FILL_FLAGS = {"none": 0, "backwards": 1, "forwards": 2, "both": 3}
STEP_POSITIONS = {"start": 1, "jump-start": 1, "end": 0, "jump-end": 0, "jump-none": 2, "jump-both": 3}
# Longhand name and the initial value that applies when neither the shorthand nor the longhand sets it.
ANIMATION_LONGHANDS = (
    ("name", "animation-name"), ("duration", "animation-duration"), ("delay", "animation-delay"),
    ("timing", "animation-timing-function"), ("iterations", "animation-iteration-count"),
    ("direction", "animation-direction"), ("fill", "animation-fill-mode"), ("play", "animation-play-state"),
)
INITIAL_ANIMATION_VALUES = {
    "name": "none", "duration": "0s", "delay": "0s", "timing": "ease", "iterations": "1",
    "direction": "normal", "fill": "none", "play": "running",
}
ANIMATION_STATES = {"running", "paused"}
TIME_VALUE = re.compile(r"^(-?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+))(ms|s)$")
PLAIN_NUMBER = re.compile(r"^-?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)$")
KEYFRAME_LENGTH = re.compile(r"^-?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:px)?$")
KEYFRAME_OFFSET = re.compile(r"^(-?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+))%$")


@dataclass
class KeyframeStop:
    offset: float
    declarations: list[tuple[str, str, int]]


@dataclass
class Keyframes:
    name: str
    line: int
    stops: list[KeyframeStop] = field(default_factory=list)
    error: str = ""


@dataclass(frozen=True)
class Timing:
    """One timing function as the engine reads it: an easing code (KUI_EASE_*, 8 for cubic-bezier, 9 for
    steps), the steps count and jump mode for steps(), and the four cubic-bezier values."""
    easing: int = 4
    steps: int = 1
    jump: int = 0
    bezier: tuple[float, float, float, float] = (0.0, 0.0, 0.0, 0.0)


@dataclass
class Animation:
    name: str
    duration: float     # ms
    iterations: float   # a negative count means infinite
    delay: float        # ms; negative starts part-way through
    direction: int      # ANIMATION_DIRECTION_FLAGS
    fill: int           # ANIMATION_FILL_FLAGS
    paused: bool
    timing: Timing      # the timing function for every keyframe segment that does not declare its own


def keyframe_offset(token: str) -> float | None:
    token = token.strip().lower()
    if token == "from":
        return 0.0
    if token == "to":
        return 100.0
    match = KEYFRAME_OFFSET.match(token)
    return float(match.group(1)) if match else None


def parse_keyframes_block(selector: str, block: str, block_line: int,
                          keyframes: dict[str, Keyframes]) -> None:
    """Collect one @keyframes block. Invalid parts stay on the record as gaps."""
    name = selector[len("@keyframes"):].strip().strip("\"'")
    entry = Keyframes(name, block_line)
    if not name:
        entry.error = "@keyframes rule has no name"
        return
    index = 0
    length = len(block)
    while index < length:
        brace = block.find("{", index)
        if brace < 0:
            break
        header = block[index:brace].strip()
        depth = 1
        cursor = brace + 1
        while cursor < length and depth > 0:
            if block[cursor] == "{":
                depth += 1
            elif block[cursor] == "}":
                depth -= 1
            cursor += 1
        inner = block[brace + 1: cursor - 1]
        line = block_line + block.count("\n", 0, brace)
        offsets = [keyframe_offset(token) for token in header.split(",")]
        if not header or any(offset is None for offset in offsets):
            entry.error = f"unsupported keyframe selector {header or '{}'}"
            return
        declarations = split_declarations(inner, block_line + block.count("\n", 0, brace + 1))
        for offset in offsets:
            entry.stops.append(KeyframeStop(offset, declarations))
        index = cursor
    if len(entry.stops) < 2:
        entry.error = f"@keyframes {name} needs at least two keyframes"
        return
    for previous, current in zip(entry.stops, entry.stops[1:]):
        if current.offset <= previous.offset:
            entry.error = f"@keyframes {name} keyframe offsets must ascend"
            return
    keyframes[name] = entry


def animation_time(token: str) -> float | None:
    match = TIME_VALUE.match(token)
    if match is None:
        return None
    number = float(match.group(1))
    return number if match.group(2) == "ms" else number * 1000.0


def split_components(text: str) -> list[str]:
    """Split on whitespace that sits outside parentheses."""
    parts: list[str] = []
    current: list[str] = []
    depth = 0
    for char in text:
        if char == "(":
            depth += 1
        elif char == ")":
            depth = max(depth - 1, 0)
        if char.isspace() and depth == 0:
            if current:
                parts.append("".join(current))
                current = []
        else:
            current.append(char)
    if current:
        parts.append("".join(current))
    return parts


def split_list(text: str) -> list[str]:
    """Split a comma-separated list on the commas that sit outside parentheses."""
    parts: list[str] = []
    current: list[str] = []
    depth = 0
    for char in text:
        if char == "(":
            depth += 1
        elif char == ")":
            depth = max(depth - 1, 0)
        if char == "," and depth == 0:
            parts.append("".join(current).strip())
            current = []
        else:
            current.append(char)
    parts.append("".join(current).strip())
    return [part for part in parts if part]


def is_timing_token(lowered: str) -> bool:
    return (lowered in EASING_NAMES or lowered in ("step-start", "step-end")
            or lowered.startswith(("cubic-bezier(", "steps(", "linear(")))


def parse_timing(token: str) -> tuple[Timing | None, str]:
    """One timing function, or None with the reason it is not supported."""
    lowered = token.strip().lower()
    if lowered in EASING_NAMES:
        return Timing(easing=EASING_NAMES[lowered]), ""
    if lowered in ("step-start", "step-end"):
        return Timing(easing=9, steps=1, jump=1 if lowered == "step-start" else 0), ""
    if lowered.startswith("cubic-bezier(") and lowered.endswith(")"):
        parts = [part.strip() for part in lowered[len("cubic-bezier("):-1].split(",")]
        if len(parts) != 4 or any(PLAIN_NUMBER.match(part) is None for part in parts):
            return None, "cubic-bezier needs four numbers"
        x1, y1, x2, y2 = (float(part) for part in parts)
        if not (0.0 <= x1 <= 1.0 and 0.0 <= x2 <= 1.0):
            return None, "cubic-bezier x values must lie between 0 and 1"
        return Timing(easing=8, bezier=(x1, y1, x2, y2)), ""
    if lowered.startswith("steps(") and lowered.endswith(")"):
        parts = [part.strip() for part in lowered[len("steps("):-1].split(",")]
        if not parts or len(parts) > 2 or PLAIN_NUMBER.match(parts[0]) is None:
            return None, "steps needs a count and an optional position"
        count = float(parts[0])
        if count != int(count) or count < 1:
            return None, "steps needs a whole count of at least one"
        position = parts[1] if len(parts) == 2 else "end"
        if position not in STEP_POSITIONS:
            return None, f"unknown steps position {position}"
        if position == "jump-none" and count < 2:
            return None, "steps with jump-none needs at least two steps"
        return Timing(easing=9, steps=int(count), jump=STEP_POSITIONS[position]), ""
    if lowered.startswith("linear("):
        return None, "linear() timing is not supported"
    return None, "unsupported timing function"


def shorthand_lists(shorthand: str, gaps: list[tuple[str, str, str, str]]) -> dict[str, list[str]]:
    """Split the animation shorthand into one raw value per longhand, with one entry per animation."""
    lists: dict[str, list[str]] = {name: [] for name, _ in ANIMATION_LONGHANDS}
    for item in split_list(shorthand):
        part: dict[str, str] = {}
        times: list[str] = []
        for token in split_components(item):
            lowered = token.lower()
            if animation_time(token) is not None:
                times.append(token)
            elif lowered == "infinite" or PLAIN_NUMBER.match(lowered):
                part["iterations"] = token
            elif lowered in ANIMATION_DIRECTION_FLAGS:
                part["direction"] = token
            elif lowered in ANIMATION_FILL_FLAGS:
                part["fill"] = token
            elif lowered in ANIMATION_STATES:
                part["play"] = token
            elif is_timing_token(lowered):
                part["timing"] = token
            elif not part.get("name"):
                part["name"] = token
            else:
                gaps.append(("animation", token, "unrecognised animation component", "ignored"))
        if len(times) > 2:
            gaps.append(("animation", item, "unexpected extra time value", "ignored"))
        if times:
            part["duration"] = times[0]
        if len(times) > 1:
            part["delay"] = times[1]
        for name, _longhand in ANIMATION_LONGHANDS:
            lists[name].append(part.get(name, INITIAL_ANIMATION_VALUES[name]))
    return lists


def parse_animations(style: Style) -> tuple[list[Animation], list[tuple[str, str, str, str]]]:
    """Read every animation on an element. The name list sets how many run; every other list repeats
    cyclically. An ignored or approximated part becomes a gap."""
    gaps: list[tuple[str, str, str, str]] = []
    lists: dict[str, list[str]] = {name: [] for name, _ in ANIMATION_LONGHANDS}
    if style.get("animation"):
        lists = shorthand_lists(style.get("animation"), gaps)
    for name, longhand in ANIMATION_LONGHANDS:
        raw = style.get(longhand)
        if raw:
            lists[name] = split_list(raw) or [INITIAL_ANIMATION_VALUES[name]]

    def pick(component: str, index: int) -> str:
        values = lists[component]
        return values[index % len(values)] if values else INITIAL_ANIMATION_VALUES[component]

    animations: list[Animation] = []
    for index in range(len(lists["name"])):
        name = pick("name", index)
        if name.lower() == "none":
            continue
        duration_raw = pick("duration", index)
        duration = animation_time(duration_raw)
        if duration is None:
            gaps.append(("animation-duration", duration_raw, "unsupported duration", "animation skipped"))
            continue
        if duration <= 0.0:
            gaps.append(("animation-duration", f"{duration:g}ms", "animation needs a positive duration",
                         "animation skipped"))
            continue
        delay_raw = pick("delay", index)
        delay = animation_time(delay_raw)
        if delay is None:
            gaps.append(("animation-delay", delay_raw, "unsupported delay", "delay ignored"))
            delay = 0.0
        timing_raw = pick("timing", index)
        timing, reason = parse_timing(timing_raw)
        if timing is None:
            gaps.append(("animation-timing-function", timing_raw, reason, "ease"))
            timing = Timing(easing=4)
        iterations_raw = pick("iterations", index).lower()
        if iterations_raw == "infinite":
            iterations = -1.0
        elif PLAIN_NUMBER.match(iterations_raw) and float(iterations_raw) >= 0.0:
            iterations = float(iterations_raw)
        else:
            gaps.append(("animation-iteration-count", iterations_raw, "unsupported iteration count", "1"))
            iterations = 1.0
        direction_raw = pick("direction", index).lower()
        direction = ANIMATION_DIRECTION_FLAGS.get(direction_raw)
        if direction is None:
            gaps.append(("animation-direction", direction_raw, "unsupported direction", "normal"))
            direction = 0
        fill_raw = pick("fill", index).lower()
        fill = ANIMATION_FILL_FLAGS.get(fill_raw)
        if fill is None:
            gaps.append(("animation-fill-mode", fill_raw, "unsupported fill mode", "none"))
            fill = 0
        play_raw = pick("play", index).lower()
        if play_raw not in ANIMATION_STATES:
            gaps.append(("animation-play-state", play_raw, "unsupported play state", "running"))
        animations.append(Animation(name, duration, iterations, delay, direction, fill,
                                    play_raw == "paused", timing))
    return animations, gaps


def timing_array(animation: Animation, offsets: list[float], segments: list[Timing]) -> list[float]:
    """The timing array the engine reads (kui_node_keyframes_timed; the layout is in engine/include/kui/kui.h):
    delay, iterations, direction, fill, paused, the stop offsets, then seven values per segment."""
    values = [0.0] * (13 + 7 * (len(offsets) - 1))
    values[0] = animation.delay
    values[1] = animation.iterations
    values[2] = float(animation.direction)
    values[3] = float(animation.fill)
    values[4] = 1.0 if animation.paused else 0.0
    for index, offset in enumerate(offsets):
        values[5 + index] = offset
    for index, timing in enumerate(segments):
        base = 13 + 7 * index
        values[base:base + 7] = [float(timing.easing), float(timing.steps), float(timing.jump), *timing.bezier]
    return values


def parse_css(text: str, line_offset: int = 0,
              keyframes: dict[str, Keyframes] | None = None,
              fonts: dict[str, str] | None = None,
              viewport_width: int | None = None,
              layers: list[str] | None = None,
              layer: int = -1,
              color_scheme: str = "light") -> tuple[list[Rule], dict[str, str], list[tuple[int, str]]]:
    text = strip_comments(text)
    rules: list[Rule] = []
    variables: dict[str, str] = {}
    unsupported: list[tuple[int, str]] = []
    if layers is None:
        layers = []
    order = 0
    index = 0
    length = len(text)
    while index < length:
        brace = text.find("{", index)
        semicolon = text.find(";", index)
        if semicolon >= 0 and (brace < 0 or semicolon < brace):
            statement = text[index:semicolon].strip()
            if statement.startswith("@layer"):
                for name in statement[6:].strip().split(","):
                    if name.strip() and name.strip() not in layers:
                        layers.append(name.strip())
            index = semicolon + 1
            continue
        if brace < 0:
            break
        selector = text[index:brace].strip()
        depth = 1
        cursor = brace + 1
        while cursor < length and depth > 0:
            if text[cursor] == "{":
                depth += 1
            elif text[cursor] == "}":
                depth -= 1
            cursor += 1
        block = text[brace + 1 : cursor - 1]
        selector_line = line_offset + line_at(text, index + len(text[index:brace]) - len(text[index:brace].lstrip()))
        if selector.startswith("@media"):
            scheme_match = re.search(
                r"\(\s*prefers-color-scheme\s*:\s*([A-Za-z-]+)\s*\)", selector, re.IGNORECASE)
            scheme = scheme_match.group(1).lower() if scheme_match else None
            if scheme is not None and scheme not in {"light", "dark"}:
                unsupported.append((selector_line, selector))
                index = cursor
                continue
            if scheme is not None and scheme != color_scheme:
                index = cursor
                continue
            maximum = re.search(r"max-width\s*:\s*([0-9.]+)px", selector)
            minimum = re.search(r"min-width\s*:\s*([0-9.]+)px", selector)
            if maximum is None:
                maximum = re.search(r"width\s*<=\s*([0-9.]+)px|([0-9.]+)px\s*>=\s*width", selector)
            if minimum is None:
                minimum = re.search(r"width\s*>=\s*([0-9.]+)px|([0-9.]+)px\s*<=\s*width", selector)
            ranged = re.search(r"([0-9.]+)px\s*<=\s*width\s*<=\s*([0-9.]+)px", selector)
            if ranged:
                minimum = ranged
                maximum = re.search(r"<=\s*width\s*<=\s*([0-9.]+)px", selector)
            if maximum is None and minimum is None and scheme is None:
                unsupported.append((selector_line, selector))
                index = cursor
                continue
            def bound(match: re.Match[str] | None) -> int | None:
                if match is None:
                    return None
                for group in match.groups():
                    if group is not None:
                        return int(float(group))
                return None
            media_max = bound(maximum)
            media_min = bound(minimum)
            inner_rules, inner_vars, inner_unsupported = parse_css(
                block, line_offset + line_at(text, brace + 1) - 1, keyframes, fonts, viewport_width, layers, layer,
                color_scheme)
            active = ((media_min is None or viewport_width is None or viewport_width >= media_min)
                      and (media_max is None or viewport_width is None or viewport_width <= media_max))
            if active:
                variables.update(inner_vars)
            unsupported.extend(inner_unsupported)
            for inner in inner_rules:
                if media_max is not None:
                    inner.media_max = media_max if inner.media_max is None else min(inner.media_max, media_max)
                if media_min is not None:
                    inner.media_min = media_min if inner.media_min is None else max(inner.media_min, media_min)
                inner.order = order
                order += 1
                rules.append(inner)
            index = cursor
            continue
        if selector.startswith("@font-face") and fonts is not None:
            declarations = {name: value for name, value, _line in
                            split_declarations(block, line_offset + line_at(text, brace + 1))}
            face = font_face_rule(declarations, selector_line)
            if face is None:
                unsupported.append((selector_line, "@font-face"))
            else:
                fonts.setdefault(face.family, []).append(face)
            index = cursor
            continue
        if selector.startswith("@keyframes"):
            if keyframes is None:
                unsupported.append((selector_line, selector.split()[0]))
            else:
                parse_keyframes_block(selector, block,
                                      line_offset + line_at(text, brace + 1) - 1, keyframes)
            index = cursor
            continue
        if selector.startswith("@layer"):
            names = [name.strip() for name in selector[6:].strip().split(",") if name.strip()]
            layer_name = names[0] if names else f"__anonymous{len(layers)}"
            if layer_name not in layers:
                layers.append(layer_name)
            layer_index = layers.index(layer_name)
            inner_rules, inner_vars, inner_unsupported = parse_css(
                block, line_offset + line_at(text, brace + 1) - 1, keyframes, fonts,
                viewport_width, layers, layer_index, color_scheme)
            variables.update(inner_vars)
            unsupported.extend(inner_unsupported)
            for inner in inner_rules:
                inner.layer = layer_index
                inner.order = order
                order += 1
                rules.append(inner)
            index = cursor
            continue
        if selector.startswith("@"):
            unsupported.append((selector_line, selector.split()[0]))
            index = cursor
            continue
        declarations = split_declarations(block, line_offset + line_at(text, brace + 1))
        for one in split_selector_list(selector):
            one = one.strip()
            if not one:
                continue
            if one == ":root":
                for name, value, _ in declarations:
                    if name.startswith("--"):
                        variables[name] = value
                continue
            pseudo = re.findall(r":([\w-]+)", one)
            if pseudo:
                if not all(name in {"hover", "focus", "focus-visible", "active",
                                    "nth-child", "nth-last-child", "first-child", "last-child", "only-child",
                                    "nth-of-type", "nth-last-of-type", "first-of-type", "last-of-type", "only-of-type",
                                    "disabled", "checked",
                                    "empty", "link", "visited", "is", "where", "has", "placeholder", "before", "after", "not"} for name in pseudo):
                    unsupported.append((selector_line, one))
                    continue
            ids = len(re.findall(r"#[\w-]+", one))
            classes = len(re.findall(r"\.[\w-]+", one))
            tags = len(re.findall(r"(?:^|[\s>])([a-zA-Z][\w-]*)", one))
            rules.append(Rule(one, declarations, (ids, classes, tags), order, None, layer))
            order += 1
        index = cursor
    return rules, variables, unsupported


def split_selector_list(value: str) -> list[str]:
    parts, depth, start = [], 0, 0
    for index, char in enumerate(value):
        if char in "([":
            depth += 1
        elif char in ")]" and depth > 0:
            depth -= 1
        elif char == "," and depth == 0:
            parts.append(value[start:index].strip())
            start = index + 1
    parts.append(value[start:].strip())
    return [part for part in parts if part]


def resolve_vars(value: str, variables: dict[str, str], depth: int = 0) -> tuple[str, bool]:
    if depth > 8:
        return value, False
    ok = True
    pattern = re.compile(r"var\(\s*(--[\w-]+)\s*(?:,\s*([^)]*))?\)")

    def replace(match: re.Match[str]) -> str:
        nonlocal ok
        name = match.group(1)
        fallback = match.group(2)
        if name in variables:
            resolved, child_ok = resolve_vars(variables[name], variables, depth + 1)
            ok = ok and child_ok
            return resolved
        if fallback is not None and fallback.strip():
            # CSS uses the fallback when the custom property is not defined.
            return fallback.strip()
        ok = False
        return ""

    return pattern.sub(replace, value), ok


def has_match(element: Element, relative: str) -> bool:
    relative = relative.strip()
    if relative.startswith(">"):
        target = relative[1:].strip()
        return any(isinstance(child, Element) and selector_matches(child, target)
                   for child in element.children)
    if relative.startswith("+"):
        target = relative[1:].strip()
        if element.parent is None:
            return False
        siblings = [child for child in element.parent.children if isinstance(child, Element)]
        position = next((i for i, child in enumerate(siblings) if child is element), None)
        return position is not None and position + 1 < len(siblings) and selector_matches(siblings[position + 1], target)
    if relative.startswith("~"):
        target = relative[1:].strip()
        if element.parent is None:
            return False
        siblings = [child for child in element.parent.children if isinstance(child, Element)]
        position = next((i for i, child in enumerate(siblings) if child is element), None)
        return position is not None and any(selector_matches(child, target) for child in siblings[position + 1:])
    for child in element.children:
        if isinstance(child, Element) and (selector_matches(child, relative) or has_match(child, relative)):
            return True
    return False


def nth_expression_matches(position: int, expression: str) -> bool:
    expression = expression.strip().lower()
    if expression == "odd":
        return position % 2 == 1
    if expression == "even":
        return position % 2 == 0
    if re.fullmatch(r"-?\d+", expression):
        return position == int(expression)
    match = re.fullmatch(r"([+-]?\d*)n\s*([+-]\s*\d+)?", expression)
    if not match:
        return False
    raw_a = match.group(1)
    a = -1 if raw_a == "-" else 1 if raw_a in ("", "+") else int(raw_a)
    b = int(match.group(2).replace(" ", "")) if match.group(2) else 0
    if a == 0:
        return position == b
    delta = position - b
    return delta * a >= 0 and delta % a == 0


def compound_matches(element: Element, compound: str) -> bool:
    if not compound:
        return True
    for match in re.finditer(r":(?:is|where)\(([^)]*)\)", compound):
        if not any(selector_matches(element, part.strip())
                   for part in match.group(1).split(",") if part.strip()):
            return False
    compound = re.sub(r":(?:is|where)\([^)]*\)", "", compound)
    for match in re.finditer(r":has\(([^)]*)\)", compound):
        if not has_match(element, match.group(1)):
            return False
    compound = re.sub(r":has\([^)]*\)", "", compound)
    negations = re.findall(r":not\(([^)]*)\)", compound)
    for negation in negations:
        for part in negation.split(","):
            if part.strip() and selector_matches(element, part.strip()):
                return False
    compound = re.sub(r":not\([^)]*\)", "", compound)
    tag_match = re.match(r"^([a-zA-Z][\w-]*)", compound)
    if tag_match and element.tag != tag_match.group(1).lower():
        return False
    for cls in re.findall(r"\.([\w-]+)", compound):
        if cls not in element.classes():
            return False
    for ident in re.findall(r"#([\w-]+)", compound):
        if element.attr("id") != ident:
            return False
    if ":visited" in compound:
        return False
    if ":link" in compound and (element.tag != "a" or not element.attr("href")):
        return False
    if ":checked" in compound and "checked" not in element.attrs and "selected" not in element.attrs:
        return False
    if ":disabled" in compound and "disabled" not in element.attrs and (element.attr("aria-disabled") or "").lower() != "true":
        return False
    if ":empty" in compound:
        if any(isinstance(child, Element) for child in element.children):
            return False
    if ":only-child" in compound and element.parent is not None:
        siblings = [child for child in element.parent.children if isinstance(child, Element)]
        if len(siblings) != 1:
            return False
    if ":only-of-type" in compound and element.parent is not None:
        siblings = [child for child in element.parent.children if isinstance(child, Element) and child.tag == element.tag]
        if len(siblings) != 1:
            return False
    typed_last = re.search(r":nth-last-of-type\(\s*([^)]+?)\s*\)", compound)
    if typed_last and element.parent is not None:
        siblings = [child for child in element.parent.children if isinstance(child, Element) and child.tag == element.tag]
        position = next((i for i, child in enumerate(siblings) if child is element), None)
        if position is None or not nth_expression_matches(len(siblings) - position, typed_last.group(1)):
            return False
    typed = re.search(r":nth-of-type\(\s*([^)]+?)\s*\)", compound)
    if typed and element.parent is not None:
        siblings = [child for child in element.parent.children if isinstance(child, Element) and child.tag == element.tag]
        position = next((i for i, child in enumerate(siblings) if child is element), None)
        if position is None or not nth_expression_matches(position + 1, typed.group(1)):
            return False
    if ":first-of-type" in compound and element.parent is not None:
        siblings = [child for child in element.parent.children if isinstance(child, Element) and child.tag == element.tag]
        if not siblings or siblings[0] is not element:
            return False
    if ":last-of-type" in compound and element.parent is not None:
        siblings = [child for child in element.parent.children if isinstance(child, Element) and child.tag == element.tag]
        if not siblings or siblings[-1] is not element:
            return False
    nth_last = re.search(r":nth-last-child\(\s*([^)]+?)\s*\)", compound)
    if nth_last and element.parent is not None:
        siblings = [child for child in element.parent.children if isinstance(child, Element)]
        position = next((i for i, child in enumerate(siblings) if child is element), None)
        if position is None or not nth_expression_matches(len(siblings) - position, nth_last.group(1)):
            return False
    nth = re.search(r":nth-child\(\s*([^)]+?)\s*\)", compound)
    if nth and element.parent is not None:
        siblings = [child for child in element.parent.children if isinstance(child, Element)]
        position = next((i for i, child in enumerate(siblings) if child is element), None)
        if position is None or not nth_expression_matches(position + 1, nth.group(1)):
            return False
    if ":first-child" in compound and element.parent is not None:
        siblings = [child for child in element.parent.children if isinstance(child, Element)]
        if not siblings or siblings[0] is not element:
            return False
    if ":last-child" in compound and element.parent is not None:
        siblings = [child for child in element.parent.children if isinstance(child, Element)]
        if not siblings or siblings[-1] is not element:
            return False
    for match in re.finditer(r"\[([\w-]+)\s*(\^=|\$=|\*=|~=|\|=|=)?\s*([^\]]*)\]", compound):
        name = match.group(1)
        operator = match.group(2)
        expected = match.group(3).strip().strip('"\'') if match.group(3) is not None else None
        actual = element.attr(name)
        if operator is None:
            if not actual:
                return False
            continue
        if expected is None:
            return False
        if operator == "=" and actual != expected:
            return False
        if operator == "^=" and not actual.startswith(expected):
            return False
        if operator == "$=" and not actual.endswith(expected):
            return False
        if operator == "*=" and expected not in actual:
            return False
        if operator == "~=" and expected not in actual.split():
            return False
        if operator == "|=" and not (actual == expected or actual.startswith(expected + "-")):
            return False
    return True


def selector_tokens(selector: str) -> list[str]:
    tokens, buffer, depth = [], "", 0
    for char in selector.strip():
        if char in "([":
            depth += 1
            buffer += char
        elif char in ")]" and depth > 0:
            depth -= 1
            buffer += char
        elif depth == 0 and char.isspace():
            if buffer:
                tokens.append(buffer)
                buffer = ""
        elif depth == 0 and char in ">+~":
            if buffer:
                tokens.append(buffer)
                buffer = ""
            tokens.append(char)
        else:
            buffer += char
    if buffer:
        tokens.append(buffer)
    return tokens


def selector_matches(element: Element, selector: str) -> bool:
    tokens = selector_tokens(selector)
    if not tokens:
        return False
    def match_from(index: int, current: Element | None, child: bool) -> bool:
        if index < 0:
            return True
        if current is None:
            return False
        token = tokens[index]
        if token == ">":
            return match_from(index - 1, current.parent, True)
        if not compound_matches(current, token):
            return False
        if index == 0:
            return True
        if tokens[index - 1] == ">":
            return match_from(index - 2, current.parent, True)
        if tokens[index - 1] in {"+", "~"}:
            if current.parent is None:
                return False
            siblings = [child for child in current.parent.children if isinstance(child, Element)]
            try:
                position = siblings.index(current)
            except ValueError:
                return False
            candidates = [siblings[position - 1]] if position > 0 else []
            if tokens[index - 1] == "~":
                candidates = list(reversed(siblings[:position]))
            for candidate in candidates:
                if match_from(index - 2, candidate, False):
                    return True
            return False
        ancestor = current.parent
        while ancestor is not None:
            if match_from(index - 1, ancestor, False):
                return True
            ancestor = ancestor.parent
        return False
    return match_from(len(tokens) - 1, element, False)


def scoped_variables(element: Element, rules: list[Rule], root_variables: dict[str, str]) -> dict[str, str]:
    variables = dict(root_variables)
    chain = []
    node = element
    while node is not None:
        chain.append(node)
        node = node.parent
    for scope in reversed(chain):
        candidates = []
        for rule in rules:
            for selector in split_selector_list(rule.selector):
                if not selector or "::" in selector:
                    continue
                if selector == ":root":
                    continue
                if selector_matches(scope, selector):
                    for name, value, declaration_line in rule.declarations:
                        if name.startswith("--"):
                            clean, _ = split_important(value)
                            candidates.append((rule.specificity, rule.order, declaration_line, name, clean))
                    break
        candidates.sort(key=lambda item: (item[0], item[1], item[2]))
        for _specificity, _order, _line, name, value in candidates:
            variables[name] = value
        inline = scope.attr("style") or ""
        for name, value in re.findall(r"(--[\w-]+)\s*:\s*([^;]+)", inline):
            variables[name] = value.strip()
    return variables


def expand_logical_property(name: str, value: str) -> list[tuple[str, str]]:
    def pair() -> tuple[str, str]:
        parts = _split_ws_top_level(value)
        return (parts[0], parts[1] if len(parts) > 1 else parts[0]) if parts else ("", "")

    pairs = {
        "padding-inline": ("padding-left", "padding-right"),
        "padding-block": ("padding-top", "padding-bottom"),
        "margin-inline": ("margin-left", "margin-right"),
        "margin-block": ("margin-top", "margin-bottom"),
        "inset-inline": ("left", "right"),
        "inset-block": ("top", "bottom"),
        "border-inline-width": ("border-left-width", "border-right-width"),
        "border-block-width": ("border-top-width", "border-bottom-width"),
        "border-inline-color": ("border-left-color", "border-right-color"),
        "border-block-color": ("border-top-color", "border-bottom-color"),
        "border-inline-style": ("border-left-style", "border-right-style"),
        "border-block-style": ("border-top-style", "border-bottom-style"),
        "border-inline": ("border-left", "border-right"),
        "border-block": ("border-top", "border-bottom"),
    }
    if name in pairs:
        if name in {"border-inline", "border-block"}:
            first = second = value
        else:
            first, second = pair()
        return [(pairs[name][0], first), (pairs[name][1], second)]
    singles = {
        "inline-size": "width", "min-inline-size": "min-width", "max-inline-size": "max-width",
        "block-size": "height", "min-block-size": "min-height", "max-block-size": "max-height",
        "inset-inline-start": "left", "inset-inline-end": "right",
        "inset-block-start": "top", "inset-block-end": "bottom",
        "padding-inline-start": "padding-left", "padding-inline-end": "padding-right",
        "padding-block-start": "padding-top", "padding-block-end": "padding-bottom",
        "margin-inline-start": "margin-left", "margin-inline-end": "margin-right",
        "margin-block-start": "margin-top", "margin-block-end": "margin-bottom",
        "border-inline-start": "border-left", "border-inline-end": "border-right",
        "border-block-start": "border-top", "border-block-end": "border-bottom",
        "border-inline-start-width": "border-left-width", "border-inline-end-width": "border-right-width",
        "border-block-start-width": "border-top-width", "border-block-end-width": "border-bottom-width",
        "border-inline-start-color": "border-left-color", "border-inline-end-color": "border-right-color",
        "border-block-start-color": "border-top-color", "border-block-end-color": "border-bottom-color",
        "border-inline-start-style": "border-left-style", "border-inline-end-style": "border-right-style",
        "border-block-start-style": "border-top-style", "border-block-end-style": "border-bottom-style",
    }
    if name in singles:
        return [(singles[name], value)]
    return []


# Bumped wherever emit rewrites an element's attributes or child list for a moment (details,
# pseudo boxes, flex order). A style cached in one epoch is never reused in another, so a result
# computed while the children are rewritten cannot serve the restored tree.
_STYLE_EPOCH = [0]


def bump_style_epoch() -> None:
    _STYLE_EPOCH[0] += 1


def apply_ua_block_defaults(element: Element, style: Style, own: set[str]) -> None:
    """Write the browser's default size and margins for a block tag, where the element sets none.

    `style` already holds the inherited font size, so an em value resolves against the element's
    own size. A heading takes its parent's size scaled by its level, and its margins are em
    multiples of that size. Paragraphs, lists, quotes and preformatted text have 1em of margin
    above and below. A list is indented 40px, a quote or figure 40px on each side, and the body
    has 8px on every side. The defaults carry no origin, so they add no report rows."""
    tag = element.tag
    if tag in HEADING_SIZE_EM and not any(name in own for name in ("font-size", "font")):
        style.values["font-size"] = f"{font_size(style, 16.0) * HEADING_SIZE_EM[tag]:.3f}px"
    size = font_size(style, 16.0)
    edges: dict[str, float] = {}
    if tag == "body":
        edges = {"top": 8.0, "right": 8.0, "bottom": 8.0, "left": 8.0}
    elif tag in HEADING_MARGIN_EM:
        edges = {"top": HEADING_MARGIN_EM[tag] * size, "bottom": HEADING_MARGIN_EM[tag] * size}
    elif tag in {"p", "pre", "ul", "ol", "dl", "menu", "blockquote", "figure"}:
        edges = {"top": size, "bottom": size}
    if tag in {"blockquote", "figure"}:
        edges.update(left=40.0, right=40.0)
    if tag == "dd":
        edges["left"] = 40.0
    for side, px in edges.items():
        if not any(name in own for name in MARGIN_PROPERTIES[side]):
            style.values[f"margin-{side}"] = f"{px:.3f}px"
    if tag in {"ul", "ol", "menu"} and not any(
            name in own for name in ("padding", "padding-left", "padding-inline", "padding-inline-start")):
        style.values["padding-left"] = "40px"


def declared_style(element: Element, rules: list[Rule], variables: dict[str, str], viewport_width: int,
                   unsupported: list[tuple[str, int, str, str, str]], css_file: str) -> Style:
    """The cascaded style of one element, cached per element.

    The result depends only on the element's position in the tree, its rules, the custom
    properties passed in, the viewport width, the file name and the style epoch. Each call
    replays the report rows that its first computation produced, so callers see the rows they
    always saw; the report writer removes duplicates.
    """
    cache = element.__dict__.setdefault("_style_cache", {})
    key = (_STYLE_EPOCH[0], id(rules), viewport_width, css_file, tuple(sorted(variables.items())))
    entry = cache.get(key)
    if entry is None:
        local: list[tuple[str, int, str, str, str]] = []
        computed = declared_style_uncached(element, rules, variables, viewport_width, local, css_file)
        entry = (dict(computed.values), dict(computed.origins), tuple(local))
        cache[key] = entry
    values, origins, reports = entry
    unsupported.extend(reports)
    return Style(dict(values), dict(origins))


def declared_style_uncached(element: Element, rules: list[Rule], variables: dict[str, str], viewport_width: int,
                            unsupported: list[tuple[str, int, str, str, str]], css_file: str) -> Style:
    variables = scoped_variables(element, rules, variables)
    matched: list[tuple[tuple[int, int, int], int, list[tuple[str, str, int]]]] = []
    for rule in rules:
        if rule.media_max is not None and viewport_width > rule.media_max:
            continue
        if rule.media_min is not None and viewport_width < rule.media_min:
            continue
        for selector in split_selector_list(rule.selector):
            selector = selector.strip()
            if not selector or "::" in selector or re.search(r":(hover|focus|active|disabled|checked)\b", selector):
                continue
            if selector_matches(element, selector):
                matched.append((rule.specificity, rule.order, rule.declarations, rule.layer))
                break
    matched.sort(key=lambda item: (
        item[3] if item[3] >= 0 else 999999, item[0], item[1]))
    parent = declared_style(element.parent, rules, variables, viewport_width, unsupported, css_file) if element.parent is not None else Style()
    inherited = {"font-size", "color", "line-height", "text-align", "white-space",
                 "font-weight", "text-transform", "visibility", "text-shadow"}
    # Form controls take their font from the UA stylesheet, so they never inherit
    # the family or style. Every other element inherits both, as CSS does.
    if element.tag not in {"button", "input", "select", "textarea"}:
        inherited |= {"font-family", "font-style"}
    style = Style({k: v for k, v in parent.values.items() if k in inherited},
                  {k: v for k, v in parent.origins.items() if k in inherited})
    if element.tag in HEADING_SIZE_EM:
        style.values["font-weight"] = "700"
    elif element.tag in {"strong", "b"}:
        style.values["font-weight"] = "bolder"
    if element.tag == "pre":
        style.values["white-space"] = "pre"
    own: set[str] = set()

    def apply_declaration(name: str, raw_value: str, line: int, origin: str,
                          important: bool) -> None:
        own.add(name)
        if not important and name.startswith("--"):
            variables[name] = raw_value
        resolved, ok = resolve_vars(raw_value, variables)
        if not ok:
            unsupported.append((css_file, line, f"{name}: {raw_value}", "unresolved custom property", "ignored"))
        clamped = re.fullmatch(r"min\(\s*100%\s*,\s*([0-9.]+px)\s*\)", resolved.strip().lower())
        if name == "width" and clamped:
            # min(100%, Npx) is a full-width box that stops at N px: a percentage width
            # with a max-width.
            style.values["max-width"] = clamped.group(1)
            style.origins["max-width"] = (origin, line)
            resolved = "100%"
        if (name in ("width", "height") and re.match(r"(min|max|clamp)\(", resolved.strip().lower())
                and parse_length(resolved) is None):
            unsupported.append((css_file, line, f"{name}: {raw_value}",
                                "math function needs lengths in px or a percentage with a known basis",
                                "ignored"))
        logical = expand_logical_property(name, resolved)
        if logical:
            for prop, value in logical:
                if value:
                    store_declared(style, prop, value, origin, line)
            return
        if name == "font":
            if resolved.strip().lower() == "inherit":
                for prop in ("font-family", "font-size", "font-weight", "font-style", "line-height", "letter-spacing"):
                    if prop in parent.values:
                        style.values[prop] = parent.values[prop]
                        style.origins[prop] = (origin, line)
                return
            match = re.match(r"^(?:(?:italic|oblique|normal|small-caps|bold|bolder|lighter|[1-9]00)\s+)*"
                             r"([0-9.]+(?:px|pt|rem|em))(?:/([^\s]+))?\s+(.+)$", resolved.strip(), re.I)
            if not match:
                unsupported.append((origin, line, f"font: {resolved}", "unsupported font shorthand", "ignored"))
                return
            size = parse_length(match.group(1))
            style.values["font-size"] = match.group(1)
            style.origins["font-size"] = (origin, line)
            if match.group(2):
                line_height = match.group(2)
                if line_height.endswith("px"):
                    line_height = str((parse_length(line_height) or 0) / max(size or 1, 1))
                style.values["line-height"] = line_height
                style.origins["line-height"] = (origin, line)
            style.values["font-family"] = match.group(3).strip()
            style.origins["font-family"] = (origin, line)
            for token in resolved.strip().split():
                if token.lower() in {"bold", "bolder", "lighter"} or re.fullmatch(r"[1-9]00", token):
                    style.values["font-weight"] = token
                    style.origins["font-weight"] = (origin, line)
                    break
            return
        if name == "text-decoration":
            expanded = expand_text_decoration(resolved)
            if expanded is None:
                issue = (origin, line, f"text-decoration: {resolved}",
                         "unsupported text-decoration shorthand", "ignored")
                if issue not in unsupported:
                    unsupported.append(issue)
                return
            for prop, prop_value in expanded.items():
                style.values[prop] = prop_value
                style.origins[prop] = (origin, line)
            return
        if resolved in {"inherit", "unset"} and name in inherited:
            resolved = parent.get(name)
        if name in ("margin", "padding"):
            # The shorthand overwrites its four longhands, as the cascade does, so a later
            # shorthand replaces an earlier `margin-bottom` and a later longhand wins its side.
            for prop, part in box_longhands(name, resolved):
                style.values[prop] = part
                style.origins[prop] = (origin, line)
        if name == "border":
            # The group shorthand resets every side in CSS, so an earlier `border-bottom` must not
            # survive it. The per-side keys are dropped and the shorthand stands for each side.
            for key in list(style.values):
                if re.fullmatch(r"border-(?:(?:top|right|bottom|left)(?:-(?:width|style|color))?|width|style|color)",
                                key):
                    style.values.pop(key, None)
                    style.origins.pop(key, None)
        style.values[name] = resolved
        style.origins[name] = (origin, line)
        if name == "place-self":
            parts = resolved.split()
            first = parts[0] if parts else ""
            second = parts[1] if len(parts) > 1 else first
            for prop, value in (("align-self", first), ("justify-self", second)):
                if value:
                    style.values[prop] = value
                    style.origins[prop] = (origin, line)
        if name in {"place-items", "place-content"}:
            parts = resolved.split()
            first = parts[0] if parts else ""
            second = parts[1] if len(parts) > 1 else first
            suffix = "items" if name == "place-items" else "content"
            for prop, value in ((f"align-{suffix}", first), (f"justify-{suffix}", second)):
                if value:
                    style.values[prop] = value
                    style.origins[prop] = (origin, line)
        if name == "inset":
            parts = resolved.split()
            lengths = [parse_length(part) for part in parts]
            if parts and all(length is not None for length in lengths):
                if len(parts) == 1:
                    edges = (lengths[0],) * 4
                elif len(parts) == 2:
                    edges = (lengths[0], lengths[1], lengths[0], lengths[1])
                elif len(parts) == 3:
                    edges = (lengths[0], lengths[1], lengths[2], lengths[1])
                else:
                    edges = (lengths[0], lengths[1], lengths[2], lengths[3])
                for side, value in zip(("top", "right", "bottom", "left"), edges):
                    style.values[side] = f"{value:.4g}px"
                    style.origins[side] = (origin, line)

    for important in (False, True):
        ordered = sorted(matched, key=lambda item: (
            (-item[3] if item[3] >= 0 else 999999) if important
            else (item[3] if item[3] >= 0 else 999999),
            item[0], item[1]))
        for _, _, declarations, _layer in ordered:
            for name, marked, line in declarations:
                clean, is_important = (marked[:-len(IMPORTANT_SUFFIX)] if marked.endswith(IMPORTANT_SUFFIX) else marked), marked.endswith(IMPORTANT_SUFFIX)
                if is_important == important:
                    apply_declaration(name, clean, line, css_file, important)
        if not important:
            inline = element.attr("style")
            if inline:
                for part in inline.split(";"):
                    if ":" in part:
                        name, value = part.split(":", 1)
                        name, value = name.strip().lower(), value.strip()
                        clean, is_important = split_important(value)
                        if not is_important:
                            apply_declaration(name, clean, element.line, "index.html", False)
        else:
            inline = element.attr("style")
            if inline:
                for part in inline.split(";"):
                    if ":" in part:
                        name, value = part.split(":", 1)
                        name, value = name.strip().lower(), value.strip()
                        clean, is_important = split_important(value)
                        if is_important:
                            apply_declaration(name, clean, element.line, "index.html", True)
    weight = style.get("font-weight")
    if weight:
        parent_weight = float(parent.get("font-weight", "400"))
        named = {"normal": 400, "bold": 700,
                 "bolder": 400 if parent_weight < 350 else 700 if parent_weight < 550 else 900,
                 "lighter": 100 if parent_weight < 550 else 400 if parent_weight < 750 else 700}
        if weight.lower() in named:
            style.values["font-weight"] = str(named[weight.lower()])
        else:
            try:
                number = float(weight)
                if not 1 <= number <= 1000: raise ValueError()
                style.values["font-weight"] = str(number)
            except ValueError:
                file, line = style.origins.get("font-weight", (css_file, element.line))
                unsupported.append((file, line, f"font-weight: {weight}", "invalid or unsupported weight", "inherited weight"))
                style.values["font-weight"] = str(parent_weight)
    if any("currentcolor" in value.lower() for value in style.values.values()):
        current = style.values.get("color") or parent.get("color") or "#000000"
        for name, value in list(style.values.items()):
            # Text decoration defaults to currentColor, which follows a hover
            # text colour; the engine resolves it against the painted colour.
            if name == "text-decoration-color":
                continue
            if "currentcolor" in value.lower():
                style.values[name] = re.sub(r"currentcolor", current, value, flags=re.IGNORECASE)
    apply_ua_block_defaults(element, style, own)
    return style


def _hsl_rgb(hue: float, saturation: float, lightness: float) -> tuple[int, int, int]:
    hue = (hue % 360.0) / 360.0
    saturation = max(0.0, min(1.0, saturation))
    lightness = max(0.0, min(1.0, lightness))
    if saturation == 0.0:
        value = int(round(lightness * 255.0))
        return (value, value, value)
    q = lightness * (1.0 + saturation) if lightness < 0.5 else lightness + saturation - lightness * saturation
    p = 2.0 * lightness - q
    def channel(t: float) -> float:
        if t < 0.0:
            t += 1.0
        if t > 1.0:
            t -= 1.0
        if t < 1.0 / 6.0:
            return p + (q - p) * 6.0 * t
        if t < 1.0 / 2.0:
            return q
        if t < 2.0 / 3.0:
            return p + (q - p) * (2.0 / 3.0 - t) * 6.0
        return p
    return tuple(int(round(channel(value) * 255.0)) for value in (hue + 1.0 / 3.0, hue, hue - 1.0 / 3.0))


def _hsl_color(value: str) -> int | None:
    match = re.match(r"hsla?\(([^)]+)\)", value)
    if not match:
        return None
    body = match.group(1).strip()
    if "/" in body:
        main, alpha_text = body.split("/", 1)
        parts = [part for part in re.split(r"[\s,]+", main.strip()) if part]
    else:
        parts = [part for part in re.split(r"[\s,]+", body) if part]
        alpha_text = parts[3] if len(parts) > 3 else None
    if len(parts) < 3:
        return None
    try:
        hue = float(parts[0].replace("deg", ""))
        saturation = float(parts[1].rstrip("%")) / 100.0
        lightness = float(parts[2].rstrip("%")) / 100.0
        alpha = float(alpha_text.rstrip("%")) / (100.0 if alpha_text and alpha_text.endswith("%") else 1.0) if alpha_text else 1.0
    except ValueError:
        return None
    alpha = max(0.0, min(1.0, alpha))
    red, green, blue = _hsl_rgb(hue, saturation, lightness)
    return ((red & 0xFF) << 24) | ((green & 0xFF) << 16) | ((blue & 0xFF) << 8) | int(round(alpha * 255.0))


def _color_body(body: str) -> tuple[list[str], float]:
    if "/" in body:
        main, alpha_text = body.split("/", 1)
        parts = [part for part in re.split(r"[\s,]+", main.strip()) if part]
    else:
        parts = [part for part in re.split(r"[\s,]+", body.strip()) if part]
        alpha_text = parts[3] if len(parts) > 3 else None
    try:
        alpha = (float(alpha_text.rstrip("%")) / (100.0 if alpha_text and alpha_text.endswith("%") else 1.0)
                 if alpha_text else 1.0)
    except ValueError:
        alpha = 1.0
    return parts, max(0.0, min(1.0, alpha))


def _linear_to_srgb(value: float) -> float:
    value = max(0.0, min(1.0, value))
    if value <= 0.0031308:
        return 12.92 * value
    return 1.055 * value ** (1.0 / 2.4) - 0.055


def _pack_rgb(red: float, green: float, blue: float, alpha: float) -> int:
    r = int(round(max(0.0, min(1.0, red)) * 255.0))
    g = int(round(max(0.0, min(1.0, green)) * 255.0))
    b = int(round(max(0.0, min(1.0, blue)) * 255.0))
    return (r << 24) | (g << 16) | (b << 8) | int(round(alpha * 255.0))


def _hwb_color(value: str) -> int | None:
    match = re.match(r"hwb\(([^)]+)\)", value)
    if not match:
        return None
    parts, alpha = _color_body(match.group(1))
    if len(parts) < 3:
        return None
    try:
        hue = float(parts[0].replace("deg", ""))
        white = float(parts[1].rstrip("%")) / 100.0
        black = float(parts[2].rstrip("%")) / 100.0
    except ValueError:
        return None
    white, black = max(0.0, white), max(0.0, black)
    if white + black >= 1.0:
        gray = white / (white + black)
        return _pack_rgb(gray, gray, gray, alpha)
    red, green, blue = _hsl_rgb(hue, 1.0, 0.5)
    scale = 1.0 - white - black
    return _pack_rgb(red / 255.0 * scale + white, green / 255.0 * scale + white,
                     blue / 255.0 * scale + white, alpha)


def _oklab_color(value: str) -> int | None:
    match = re.match(r"okl(ab|ch)\(([^)]+)\)", value)
    if not match:
        return None
    parts, alpha = _color_body(match.group(2))
    if len(parts) < 3:
        return None
    try:
        lightness = float(parts[0].rstrip("%")) / (100.0 if parts[0].endswith("%") else 1.0)
        if match.group(1) == "ch":
            chroma = float(parts[1].rstrip("%")) / (100.0 if parts[1].endswith("%") else 1.0)
            hue = math.radians(float(parts[2].replace("deg", "")))
            a = chroma * math.cos(hue)
            b = chroma * math.sin(hue)
        else:
            a = float(parts[1])
            b = float(parts[2])
    except ValueError:
        return None
    l_ = lightness + 0.3963377774 * a + 0.2158037573 * b
    m_ = lightness - 0.1055613458 * a - 0.0638541728 * b
    s_ = lightness - 0.0894841775 * a - 1.2914855480 * b
    l, m, s = l_ ** 3, m_ ** 3, s_ ** 3
    red = 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s
    green = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s
    blue = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s
    return _pack_rgb(_linear_to_srgb(red), _linear_to_srgb(green), _linear_to_srgb(blue), alpha)


def _lab_color(value: str) -> int | None:
    match = re.match(r"l(ab|ch)\(([^)]+)\)", value)
    if not match:
        return None
    parts, alpha = _color_body(match.group(2))
    if len(parts) < 3:
        return None
    try:
        lightness = float(parts[0].rstrip("%"))
        if match.group(1) == "ch":
            chroma = float(parts[1].rstrip("%"))
            if parts[1].endswith("%"):
                chroma *= 1.5
            hue = math.radians(float(parts[2].replace("deg", "")))
            a = chroma * math.cos(hue)
            b = chroma * math.sin(hue)
        else:
            a = float(parts[1].rstrip("%"))
            b = float(parts[2].rstrip("%"))
            if parts[1].endswith("%"):
                a *= 1.25
            if parts[2].endswith("%"):
                b *= 1.25
    except ValueError:
        return None
    fy = (lightness + 16.0) / 116.0
    fx = fy + a / 500.0
    fz = fy - b / 200.0

    def inverse(t: float) -> float:
        cube = t * t * t
        return cube if cube > 216.0 / 24389.0 else (116.0 * t - 16.0) / (24389.0 / 27.0)

    x50 = 0.96422 * inverse(fx)
    y50 = 1.0 * inverse(fy)
    z50 = 0.82521 * inverse(fz)
    x65 = 0.9554734 * x50 - 0.0230985 * y50 + 0.0632593 * z50
    y65 = -0.0283697 * x50 + 1.0099955 * y50 + 0.0210414 * z50
    z65 = 0.0123140 * x50 - 0.0205077 * y50 + 1.3303659 * z50
    red = 3.2406 * x65 - 1.5372 * y65 - 0.4986 * z65
    green = -0.9689 * x65 + 1.8758 * y65 + 0.0415 * z65
    blue = 0.0557 * x65 - 0.2040 * y65 + 1.0570 * z65
    return _pack_rgb(_linear_to_srgb(red), _linear_to_srgb(green), _linear_to_srgb(blue), alpha)


def _color_function(value: str) -> int | None:
    match = re.match(r"color\(([^)]+)\)", value)
    if not match:
        return None
    body = match.group(1).strip()
    alpha_text = None
    if "/" in body:
        body, alpha_text = body.split("/", 1)
    parts = [part for part in re.split(r"[\s,]+", body.strip()) if part]
    try:
        alpha = (float(alpha_text.strip().rstrip("%")) /
                 (100.0 if alpha_text.strip().endswith("%") else 1.0) if alpha_text else 1.0)
    except ValueError:
        alpha = 1.0
    alpha = max(0.0, min(1.0, alpha))
    if len(parts) < 4:
        return None
    space = parts[0]
    try:
        components = [float(part.rstrip("%")) / (100.0 if part.endswith("%") else 1.0)
                      for part in parts[1:4]]
    except ValueError:
        return None
    red, green, blue = components
    if space == "srgb":
        return _pack_rgb(red, green, blue, alpha)
    if space == "srgb-linear":
        return _pack_rgb(_linear_to_srgb(red), _linear_to_srgb(green), _linear_to_srgb(blue), alpha)
    if space == "display-p3":
        def encoded(component: float) -> float:
            component = max(0.0, min(1.0, component))
            return component / 12.92 if component <= 0.04045 else ((component + 0.055) / 1.055) ** 2.4
        pr, pg, pb = encoded(red), encoded(green), encoded(blue)
        sr = 1.2249401 * pr - 0.2249404 * pg
        sg = -0.0420569 * pr + 1.0420571 * pg
        sb = -0.0196376 * pr - 0.0786361 * pg + 1.0982735 * pb
        return _pack_rgb(_linear_to_srgb(sr), _linear_to_srgb(sg), _linear_to_srgb(sb), alpha)
    return None


def _split_ws_top_level(value: str) -> list[str]:
    parts: list[str] = []
    depth = 0
    start = 0
    for index, char in enumerate(value):
        if char == "(":
            depth += 1
        elif char == ")":
            depth = max(0, depth - 1)
        elif char.isspace() and depth == 0:
            if index > start:
                parts.append(value[start:index])
            start = index + 1
    if start < len(value):
        parts.append(value[start:])
    return parts


def _split_top_level(value: str, separator: str = ",") -> list[str]:
    parts: list[str] = []
    depth = 0
    start = 0
    for index, char in enumerate(value):
        if char == "(":
            depth += 1
        elif char == ")":
            depth = max(0, depth - 1)
        elif char == separator and depth == 0:
            parts.append(value[start:index])
            start = index + 1
    parts.append(value[start:])
    return parts


def _color_mix(value: str) -> int | None:
    match = re.match(r"color-mix\(in\s+([a-z-]+)\s*,\s*(.+)\)", value)
    if not match or match.group(1) not in {"srgb", "srgb-linear"}:
        return None
    pieces = _split_top_level(match.group(2))
    if len(pieces) != 2:
        return None
    parsed: list[tuple[int, float]] = []
    for piece in pieces:
        text = piece.strip()
        percentage = None
        percent_match = re.search(r"([0-9.]+)%\s*$", text)
        if percent_match:
            percentage = float(percent_match.group(1))
            text = text[:percent_match.start()].strip()
        color = parse_color(text)
        if color is None:
            return None
        parsed.append((color, percentage))
    first_pct, second_pct = parsed[0][1], parsed[1][1]
    if first_pct is None and second_pct is None:
        first_pct = second_pct = 50.0
    elif first_pct is None:
        first_pct = max(0.0, 100.0 - second_pct)
    elif second_pct is None:
        second_pct = max(0.0, 100.0 - first_pct)
    total = first_pct + second_pct
    if total <= 0.0:
        return None
    first_pct, second_pct = first_pct / total, second_pct / total
    components = []
    alphas = []
    for color, _ in parsed:
        channels = [((color >> shift) & 0xFF) / 255.0 for shift in (24, 16, 8)]
        alpha = (color & 0xFF) / 255.0
        if match.group(1) == "srgb-linear":
            channels = [channel / 12.92 if channel <= 0.04045
                        else ((channel + 0.055) / 1.055) ** 2.4 for channel in channels]
        components.append(channels)
        alphas.append(alpha)
    alpha = alphas[0] * first_pct + alphas[1] * second_pct
    mixed = []
    for index in range(3):
        premultiplied = (components[0][index] * alphas[0] * first_pct +
                         components[1][index] * alphas[1] * second_pct)
        mixed.append(premultiplied / alpha if alpha > 0.0 else 0.0)
    if match.group(1) == "srgb-linear":
        mixed = [_linear_to_srgb(channel) for channel in mixed]
    return _pack_rgb(mixed[0], mixed[1], mixed[2], alpha)


def _light_dark_color(value: str) -> int | None:
    match = re.match(r"light-dark\((.+)\)", value)
    if not match:
        return None
    pieces = _split_top_level(match.group(1))
    if len(pieces) != 2:
        return None
    return parse_color(pieces[0])


def parse_color(value: str) -> int | None:
    value = value.strip().lower()
    named = {
        "transparent": 0x00000000,
        "aliceblue": 0xF0F8FFFF,
        "antiquewhite": 0xFAEBD7FF,
        "aqua": 0x00FFFFFF,
        "aquamarine": 0x7FFFD4FF,
        "azure": 0xF0FFFFFF,
        "beige": 0xF5F5DCFF,
        "bisque": 0xFFE4C4FF,
        "black": 0x000000FF,
        "blanchedalmond": 0xFFEBCDFF,
        "blue": 0x0000FFFF,
        "blueviolet": 0x8A2BE2FF,
        "brown": 0xA52A2AFF,
        "burlywood": 0xDEB887FF,
        "cadetblue": 0x5F9EA0FF,
        "chartreuse": 0x7FFF00FF,
        "chocolate": 0xD2691EFF,
        "coral": 0xFF7F50FF,
        "cornflowerblue": 0x6495EDFF,
        "cornsilk": 0xFFF8DCFF,
        "crimson": 0xDC143CFF,
        "cyan": 0x00FFFFFF,
        "darkblue": 0x00008BFF,
        "darkcyan": 0x008B8BFF,
        "darkgoldenrod": 0xB8860BFF,
        "darkgray": 0xA9A9A9FF,
        "darkgreen": 0x006400FF,
        "darkgrey": 0xA9A9A9FF,
        "darkkhaki": 0xBDB76BFF,
        "darkmagenta": 0x8B008BFF,
        "darkolivegreen": 0x556B2FFF,
        "darkorange": 0xFF8C00FF,
        "darkorchid": 0x9932CCFF,
        "darkred": 0x8B0000FF,
        "darksalmon": 0xE9967AFF,
        "darkseagreen": 0x8FBC8FFF,
        "darkslateblue": 0x483D8BFF,
        "darkslategray": 0x2F4F4FFF,
        "darkslategrey": 0x2F4F4FFF,
        "darkturquoise": 0x00CED1FF,
        "darkviolet": 0x9400D3FF,
        "deeppink": 0xFF1493FF,
        "deepskyblue": 0x00BFFFFF,
        "dimgray": 0x696969FF,
        "dimgrey": 0x696969FF,
        "dodgerblue": 0x1E90FFFF,
        "firebrick": 0xB22222FF,
        "floralwhite": 0xFFFAF0FF,
        "forestgreen": 0x228B22FF,
        "fuchsia": 0xFF00FFFF,
        "gainsboro": 0xDCDCDCFF,
        "ghostwhite": 0xF8F8FFFF,
        "gold": 0xFFD700FF,
        "goldenrod": 0xDAA520FF,
        "gray": 0x808080FF,
        "green": 0x008000FF,
        "greenyellow": 0xADFF2FFF,
        "grey": 0x808080FF,
        "honeydew": 0xF0FFF0FF,
        "hotpink": 0xFF69B4FF,
        "indianred": 0xCD5C5CFF,
        "indigo": 0x4B0082FF,
        "ivory": 0xFFFFF0FF,
        "khaki": 0xF0E68CFF,
        "lavender": 0xE6E6FAFF,
        "lavenderblush": 0xFFF0F5FF,
        "lawngreen": 0x7CFC00FF,
        "lemonchiffon": 0xFFFACDFF,
        "lightblue": 0xADD8E6FF,
        "lightcoral": 0xF08080FF,
        "lightcyan": 0xE0FFFFFF,
        "lightgoldenrodyellow": 0xFAFAD2FF,
        "lightgray": 0xD3D3D3FF,
        "lightgreen": 0x90EE90FF,
        "lightgrey": 0xD3D3D3FF,
        "lightpink": 0xFFB6C1FF,
        "lightsalmon": 0xFFA07AFF,
        "lightseagreen": 0x20B2AAFF,
        "lightskyblue": 0x87CEFAFF,
        "lightslategray": 0x778899FF,
        "lightslategrey": 0x778899FF,
        "lightsteelblue": 0xB0C4DEFF,
        "lightyellow": 0xFFFFE0FF,
        "lime": 0x00FF00FF,
        "limegreen": 0x32CD32FF,
        "linen": 0xFAF0E6FF,
        "magenta": 0xFF00FFFF,
        "maroon": 0x800000FF,
        "mediumaquamarine": 0x66CDAAFF,
        "mediumblue": 0x0000CDFF,
        "mediumorchid": 0xBA55D3FF,
        "mediumpurple": 0x9370DBFF,
        "mediumseagreen": 0x3CB371FF,
        "mediumslateblue": 0x7B68EEFF,
        "mediumspringgreen": 0x00FA9AFF,
        "mediumturquoise": 0x48D1CCFF,
        "mediumvioletred": 0xC71585FF,
        "midnightblue": 0x191970FF,
        "mintcream": 0xF5FFFAFF,
        "mistyrose": 0xFFE4E1FF,
        "moccasin": 0xFFE4B5FF,
        "navajowhite": 0xFFDEADFF,
        "navy": 0x000080FF,
        "oldlace": 0xFDF5E6FF,
        "olive": 0x808000FF,
        "olivedrab": 0x6B8E23FF,
        "orange": 0xFFA500FF,
        "orangered": 0xFF4500FF,
        "orchid": 0xDA70D6FF,
        "palegoldenrod": 0xEEE8AAFF,
        "palegreen": 0x98FB98FF,
        "paleturquoise": 0xAFEEEEFF,
        "palevioletred": 0xDB7093FF,
        "papayawhip": 0xFFEFD5FF,
        "peachpuff": 0xFFDAB9FF,
        "peru": 0xCD853FFF,
        "pink": 0xFFC0CBFF,
        "plum": 0xDDA0DDFF,
        "powderblue": 0xB0E0E6FF,
        "purple": 0x800080FF,
        "rebeccapurple": 0x663399FF,
        "red": 0xFF0000FF,
        "rosybrown": 0xBC8F8FFF,
        "royalblue": 0x4169E1FF,
        "saddlebrown": 0x8B4513FF,
        "salmon": 0xFA8072FF,
        "sandybrown": 0xF4A460FF,
        "seagreen": 0x2E8B57FF,
        "seashell": 0xFFF5EEFF,
        "sienna": 0xA0522DFF,
        "silver": 0xC0C0C0FF,
        "skyblue": 0x87CEEBFF,
        "slateblue": 0x6A5ACDFF,
        "slategray": 0x708090FF,
        "slategrey": 0x708090FF,
        "snow": 0xFFFAFAFF,
        "springgreen": 0x00FF7FFF,
        "steelblue": 0x4682B4FF,
        "tan": 0xD2B48CFF,
        "teal": 0x008080FF,
        "thistle": 0xD8BFD8FF,
        "tomato": 0xFF6347FF,
        "turquoise": 0x40E0D0FF,
        "violet": 0xEE82EEFF,
        "wheat": 0xF5DEB3FF,
        "white": 0xFFFFFFFF,
        "whitesmoke": 0xF5F5F5FF,
        "yellow": 0xFFFF00FF,
        "yellowgreen": 0x9ACD32FF,
    }
    if value in named:
        return named[value]
    light_dark = _light_dark_color(value)
    if light_dark is not None:
        return light_dark
    mixed = _color_mix(value)
    if mixed is not None:
        return mixed
    lab = _lab_color(value)
    if lab is not None:
        return lab
    color_function = _color_function(value)
    if color_function is not None:
        return color_function
    hwb = _hwb_color(value)
    if hwb is not None:
        return hwb
    oklab = _oklab_color(value)
    if oklab is not None:
        return oklab
    hsl = _hsl_color(value)
    if hsl is not None:
        return hsl
    if value.startswith("#"):
        digits = value[1:]
        if len(digits) == 3:
            digits = "".join(ch * 2 for ch in digits)
        if len(digits) == 4:
            digits = "".join(ch * 2 for ch in digits)
        if len(digits) == 6:
            return (int(digits, 16) << 8) | 0xFF
        if len(digits) == 8:
            return int(digits, 16)
    match = re.match(r"rgba?\(([^)]+)\)", value)
    if match:
        body = match.group(1).strip()
        if "/" in body:
            main, alpha_text = body.split("/", 1)
            parts = [part for part in re.split(r"[\s,]+", main.strip()) if part]
        else:
            parts = [part for part in re.split(r"[\s,]+", body) if part]
            alpha_text = parts[3] if len(parts) > 3 else None
        if len(parts) >= 3:
            channels = []
            for part in parts[:3]:
                number = float(part.rstrip("%"))
                channels.append(number * 2.55 if part.endswith("%") else number)
            r, g, b = (max(0, min(255, int(round(channel)))) for channel in channels)
            if alpha_text:
                alpha = float(alpha_text.rstrip("%"))
                alpha = alpha / 100.0 if alpha_text.endswith("%") else alpha
            else:
                alpha = 1.0
            a = max(0, min(255, int(round(alpha * 255.0))))
            return ((r & 0xFF) << 24) | ((g & 0xFF) << 16) | ((b & 0xFF) << 8) | (a & 0xFF)
    return None


# -- CSS filter colour transforms ------------------------------------------
#
# `grayscale()`, `brightness()` and `contrast()` are affine transforms of the
# sRGB colour channels.  Chromium applies them to the sRGB encoded values, not
# to linear-light values, and clamps after every function in the chain.  Alpha
# is unchanged.  Because alpha compositing is a convex combination of colours,
# an affine colour transform commutes with it, so applying the transform to
# every emitted colour is equivalent to filtering the composited element
# group, including overlapping descendants.  This is what lets the converter
# express the group filter without an offscreen render pass.

FILTER_FUNCTION_NAMES = ("grayscale", "brightness", "contrast", "sepia",
                         "saturate", "hue-rotate", "invert")
FILTER_LAYER_NAMES = ("blur", "drop-shadow")

FILTER_NUMBER = re.compile(r"[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(%)?")
FILTER_ANGLE = re.compile(r"([+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+))(deg|rad|grad|turn)?", re.IGNORECASE)


@dataclass(frozen=True)
class FilterOp:
    """One supported CSS filter function."""

    kind: str
    amount: float


def parse_filter_chain(value: str) -> tuple[list[FilterOp], str | None]:
    """Parse a CSS `filter` value into affine colour operations.

    Returns `(ops, None)` for a valid chain, `([], None)` for `none` or an
    empty value, and `([], reason)` when part of the chain cannot be applied
    exactly.  The caller reports the reason instead of approximating.
    """
    text = value.strip()
    if not text or text.lower() == "none":
        return [], None
    ops: list[FilterOp] = []
    layer_functions = 0
    index = 0
    length = len(text)
    while index < length:
        while index < length and text[index].isspace():
            index += 1
        if index >= length:
            break
        match = re.match(r"([a-zA-Z-]+)\s*\(", text[index:])
        if not match:
            return [], f"filter function list is outside the supported subset: {text}"
        name = match.group(1).lower()
        open_at = index + match.end() - 1
        depth = 0
        end = -1
        for at in range(open_at, length):
            if text[at] == "(":
                depth += 1
            elif text[at] == ")":
                depth -= 1
                if depth == 0:
                    end = at
                    break
        if end < 0:
            return [], f"filter function list is unbalanced: {text}"
        body = text[open_at + 1:end].strip()
        index = end + 1
        if name in FILTER_LAYER_NAMES:
            # blur() and drop-shadow() are node layers; parse_filter_layers reads them.
            layer_functions += 1
            continue
        if name not in FILTER_FUNCTION_NAMES:
            return [], f"filter function '{name}()' is outside the supported subset"
        amount = 0.0 if name == "hue-rotate" else 1.0
        if body:
            if name == "hue-rotate":
                angle_match = FILTER_ANGLE.fullmatch(body)
                if angle_match is None:
                    return [], f"filter function '{name}()' has an invalid argument"
                amount = float(angle_match.group(1))
                if angle_match.group(2) is None and amount != 0.0:
                    # CSS accepts an unitless angle only as zero.
                    return [], f"filter function '{name}()' has an invalid argument"
                unit = (angle_match.group(2) or "deg").lower()
                if unit == "rad":
                    amount *= 180.0 / math.pi
                elif unit == "grad":
                    amount *= 0.9
                elif unit == "turn":
                    amount *= 360.0
            else:
                amount_match = FILTER_NUMBER.fullmatch(body)
                if amount_match is None:
                    return [], f"filter function '{name}()' has an invalid argument"
                amount = float(body.rstrip("%"))
                if body.endswith("%"):
                    amount /= 100.0
        if name != "hue-rotate" and amount < 0.0:
            # Chromium rejects negative amounts for every function; the whole
            # declaration is then dropped rather than partially applied.
            return [], f"filter function '{name}()' requires a non-negative amount"
        if name in {"grayscale", "sepia", "invert"}:
            # These functions clamp amounts above 100% to 100%.
            amount = min(1.0, amount)
        ops.append(FilterOp(name, amount))
    if not ops and not layer_functions:
        return [], f"filter function list is outside the supported subset: {text}"
    layers = parse_filter_layers(text)
    if layers.issues:
        return [], layers.issues[0]
    return ops, None


def filter_matrix(op: FilterOp) -> tuple[tuple[float, float, float], tuple[float, float, float], tuple[float, float, float], tuple[float, float, float]]:
    """Return the 3x3 colour matrix and channel offset for one filter op."""
    kind, amount = op.kind, op.amount
    one = ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))
    if kind == "brightness":
        return ((amount, 0.0, 0.0), (0.0, amount, 0.0), (0.0, 0.0, amount)), (0.0, 0.0, 0.0)
    if kind == "contrast":
        offset = 0.5 * (1.0 - amount)
        return ((amount, 0.0, 0.0), (0.0, amount, 0.0), (0.0, 0.0, amount)), (offset, offset, offset)
    if kind == "invert":
        scale = 1.0 - 2.0 * amount
        return ((scale, 0.0, 0.0), (0.0, scale, 0.0), (0.0, 0.0, scale)), (amount, amount, amount)
    if kind == "grayscale":
        luminance = (0.2126, 0.7152, 0.0722)
        return tuple(tuple(channel * (1.0 - amount) + weight * amount for channel, weight in zip(row, luminance))
                     for row in one), (0.0, 0.0, 0.0)
    if kind == "sepia":
        sepia = ((0.393, 0.769, 0.189), (0.349, 0.686, 0.168), (0.272, 0.534, 0.131))
        return tuple(tuple(amount * value + (1.0 - amount) * identity
                            for value, identity in zip(row, base_row))
                     for row, base_row in zip(sepia, one)), (0.0, 0.0, 0.0)
    if kind == "saturate":
        return (
            (0.213 + 0.787 * amount, 0.715 - 0.715 * amount, 0.072 - 0.072 * amount),
            (0.213 - 0.213 * amount, 0.715 + 0.285 * amount, 0.072 - 0.072 * amount),
            (0.213 - 0.213 * amount, 0.715 - 0.715 * amount, 0.072 + 0.928 * amount),
        ), (0.0, 0.0, 0.0)
    # hue-rotate
    angle = math.radians(amount)
    cosine, sine = math.cos(angle), math.sin(angle)
    return (
        (0.213 + cosine * 0.787 - sine * 0.213,
         0.715 - cosine * 0.715 - sine * 0.715,
         0.072 - cosine * 0.072 + sine * 0.928),
        (0.213 - cosine * 0.213 + sine * 0.143,
         0.715 + cosine * 0.285 + sine * 0.140,
         0.072 - cosine * 0.072 - sine * 0.283),
        (0.213 - cosine * 0.213 - sine * 0.787,
         0.715 - cosine * 0.715 + sine * 0.715,
         0.072 + cosine * 0.928 + sine * 0.072),
    ), (0.0, 0.0, 0.0)


def filter_calls(text: str) -> list[tuple[str, str, int]]:
    """The top-level functions of a valid filter list: (name, argument, offset after the close paren)."""
    calls: list[tuple[str, str, int]] = []
    for match in re.finditer(r"([a-zA-Z-]+)\s*\(", text):
        if calls and match.start() < calls[-1][2]:
            continue
        depth = 0
        close = -1
        for at in range(match.end() - 1, len(text)):
            if text[at] == "(":
                depth += 1
            elif text[at] == ")":
                depth -= 1
                if depth == 0:
                    close = at
                    break
        if close < 0:
            break
        calls.append((match.group(1).lower(), text[match.end():close].strip(), close + 1))
    return calls


@dataclass
class FilterLayers:
    """The blur and drop-shadow that one filter value puts on a node.

    `blur` is a standard deviation in CSS px. Blurs add in variance, as Gaussians
    do. `shadow` is (x offset, y offset, blur radius, colour): the radius is CSS's,
    and the engine halves it to a standard deviation. The colour already carries
    the colour functions listed after the shadow.
    """

    blur: float = 0.0
    shadow: tuple[float, float, float, int] | None = None
    issues: list[str] = field(default_factory=list)


def parse_drop_shadow(argument: str, current_colour: int,
                      after: list[FilterOp]) -> tuple[float, float, float, int] | None:
    """Read `x y [blur] [colour]` in any order. None when CSS would reject the arguments."""
    lengths: list[float] = []
    colour: int | None = None
    for token in _split_ws_top_level(argument):
        length = parse_length(token)
        if length is not None:
            lengths.append(length)
        elif colour is None:
            colour = parse_color(token)
            if colour is None:
                return None
        else:
            return None
    if len(lengths) not in (2, 3) or (len(lengths) == 3 and lengths[2] < 0.0):
        return None
    shadow_colour = current_colour if colour is None else colour
    if after:
        shadow_colour = apply_filter(shadow_colour, after)
    radius = lengths[2] if len(lengths) == 3 else 0.0
    return lengths[0], lengths[1], radius, shadow_colour


def parse_filter_layers(value: str, current_colour: int = 0x000000FF) -> FilterLayers:
    """Read blur() and drop-shadow() from a filter value, in list order.

    The engine blurs a node together with what it paints, then draws the shadow
    from that blurred result, so `blur()` before `drop-shadow()` matches CSS. A
    `blur()` after a shadow, a second shadow, or an argument CSS rejects has no
    engine equivalent: the layers carry issues, and parse_filter_chain rejects the
    whole value, as CSS rejects a declaration with one invalid function. A
    drop-shadow() without a colour takes `current_colour`.
    """
    layers = FilterLayers()
    text = value.strip()
    if not text or text.lower() == "none":
        return layers
    blur_variance = 0.0
    shadows = 0
    for name, argument, end in filter_calls(text):
        if name == "blur":
            length = parse_length(argument) if argument else 0.0
            if length is None:
                layers.issues.append(f"blur({argument}) is not a length")
            elif length < 0.0:
                layers.issues.append("blur() requires a non-negative length")
            elif shadows:
                layers.issues.append("blur() after drop-shadow() has no engine equivalent")
            else:
                blur_variance += length * length
        elif name == "drop-shadow":
            shadows += 1
            if shadows > 1:
                layers.issues.append("only one drop-shadow() per element has an engine equivalent")
                continue
            shadow = parse_drop_shadow(argument, current_colour, parse_filter_chain(text[end:])[0])
            if shadow is None:
                layers.issues.append(f"drop-shadow({argument}) is not a valid shadow")
            else:
                layers.shadow = shadow
    if layers.issues:
        return FilterLayers(issues=layers.issues)
    layers.blur = blur_variance ** 0.5
    return layers


def apply_filter(color: int, ops: list[FilterOp]) -> int:
    """Apply a filter chain to one 0xRRGGBBAA colour, preserving alpha."""
    if not ops:
        return color
    alpha = color & 0xFF
    if alpha == 0:
        # An invisible colour stays the transparent sentinel; filtering its
        # RGB channels cannot affect the composited result.
        return color
    red = ((color >> 24) & 0xFF) / 255.0
    green = ((color >> 16) & 0xFF) / 255.0
    blue = ((color >> 8) & 0xFF) / 255.0
    for op in ops:
        matrix, offset = filter_matrix(op)
        red, green, blue = (
            matrix[0][0] * red + matrix[0][1] * green + matrix[0][2] * blue + offset[0],
            matrix[1][0] * red + matrix[1][1] * green + matrix[1][2] * blue + offset[1],
            matrix[2][0] * red + matrix[2][1] * green + matrix[2][2] * blue + offset[2],
        )
        # Chromium clamps after each function, not only at the end of the
        # chain.  This matters for chains such as contrast(2) brightness(.5).
        red = min(1.0, max(0.0, red))
        green = min(1.0, max(0.0, green))
        blue = min(1.0, max(0.0, blue))

    def channel(value: float) -> int:
        # A tiny epsilon keeps exact half values (for example contrast(2) on
        # #e11d48 blue = 16.5) from falling to the wrong side through binary
        # floating-point error.  Chromium rounds that case up.
        return max(0, min(255, int(math.floor(value * 255.0 + 0.5 + 1e-9))))

    return ((channel(red) << 24) | (channel(green) << 16) |
            (channel(blue) << 8) | alpha)


def filter_stops_leave_gamut(value: str, ops: list[FilterOp]) -> bool:
    """True when a gradient stop leaves [0, 1] at any step of the filter chain.

    Filtering stop colours is exact only while every intermediate stop value
    stays in range. Otherwise clamping the stops and then interpolating differs
    from interpolating and clamping per pixel, which is what Chromium does.
    """
    if not ops:
        return False
    for match in CSS_COLOR_TOKEN.finditer(value):
        parsed = parse_color(match.group(0))
        if parsed is None:
            continue
        values = [((parsed >> shift) & 0xFF) / 255.0 for shift in (24, 16, 8)]
        for op in ops:
            matrix, offset = filter_matrix(op)
            raw = [matrix[row][0] * values[0] + matrix[row][1] * values[1]
                   + matrix[row][2] * values[2] + offset[row] for row in range(3)]
            if any(channel < -1e-9 or channel > 1.0 + 1e-9 for channel in raw):
                return True
            values = [min(1.0, max(0.0, channel)) for channel in raw]
    return False


def filter_colour_transform(ops: list[FilterOp]):
    """Per-sample filter for sampled paint assets, with `apply_filter` rounding.

    Samples are (red, green, blue, alpha): channels in 0-255 and alpha in 0-1,
    as produced by `css_paint._dense_stops`. Clamping after each function
    matches `apply_filter` and Chromium's per-pixel behaviour.
    """
    def transform(color):
        values = [min(255.0, max(0.0, float(channel))) / 255.0 for channel in color[:3]]
        for op in ops:
            matrix, offset = filter_matrix(op)
            values = [min(1.0, max(0.0, matrix[row][0] * values[0] + matrix[row][1] * values[1]
                                   + matrix[row][2] * values[2] + offset[row]))
                      for row in range(3)]
        red, green, blue = (int(math.floor(channel * 255.0 + 0.5 + 1e-9)) for channel in values)
        return (red, green, blue, color[3])
    return transform


def css_color_literal(color: int) -> str:
    """Serialise a colour as CSS for generated SVG and paint assets."""
    alpha = color & 0xFF
    red = (color >> 24) & 0xFF
    green = (color >> 16) & 0xFF
    blue = (color >> 8) & 0xFF
    if alpha == 255:
        return f"#{red:02x}{green:02x}{blue:02x}"
    if alpha == 0:
        return "transparent"
    return f"rgba({red}, {green}, {blue}, {alpha / 255.0:.4f})"


# Argument names that carry a colour in the emitted .kes code.  Filtering the
# generated code at each element applies that element's own filter to its own
# colours and to its descendants' code as the child expressions bubble up, in
# the same order as nested CSS filters.
FILTER_COLOR_ARGUMENT = re.compile(
    r"\b(fillColor|textColor|borderColor|borderLeftColor|borderTopColor|"
    r"borderRightColor|borderBottomColor|hoverFillColor|hoverBorderColor|"
    r"hoverTextColor|activeFillColor|activeBorderColor|activeTextColor|"
    r"focusFillColor|focusBorderColor|focusVisibleFillColor|focusVisibleBorderColor|placeholderColor|shadowColor|shadow2Color|shadow3Color|filterShadowColor|"
    r"outlineColor|decorationColor|textShadowColor|gradientA|gradientB|"
    r"gradientC|gradientD) = 0x([0-9A-Fa-f]{8})")


def filter_code_colors(code: str, ops: list[FilterOp]) -> str:
    """Transform every colour literal in one emitted element expression."""
    if not ops:
        return code
    def replace(match: re.Match[str]) -> str:
        color = int(match.group(2), 16)
        return f"{match.group(1)} = 0x{apply_filter(color, ops):08X}"
    return FILTER_COLOR_ARGUMENT.sub(replace, code)


CSS_COLOR_TOKEN = re.compile(
    r"#[0-9a-fA-F]{3,8}\b|(?:rgba?|hsla?|hwb|lab|lch|oklab|oklch)\([^)]*\)|"
    r"\b(?:transparent|white|black|red|blue|green|gray|grey)\b", re.IGNORECASE)


def filter_css_colors(value: str, ops: list[FilterOp]) -> str:
    """Transform colour tokens in CSS paint text used to generate assets."""
    if not ops:
        return value
    def replace(match: re.Match[str]) -> str:
        parsed = parse_color(match.group(0))
        if parsed is None:
            return match.group(0)
        return css_color_literal(apply_filter(parsed, ops))
    return CSS_COLOR_TOKEN.sub(replace, value)


RASTER_SUFFIXES = {".png", ".jpg", ".jpeg", ".gif", ".webp", ".bmp", ".tif",
                   ".tiff", ".ico", ".avif", ".heic", ".heif"}

# Generated filtered raster copies are always lossless PNG: the transform is
# per-pixel exact, and re-encoding a JPEG would add a second generation of
# loss on top of the filter.
FILTERED_RASTER_SUFFIX = ".png"

# A 1x1 transparent PNG written when a raster asset cannot be decoded.  It
# keeps the element box (and its layout) while never painting the asset
# unfiltered; the caller reports the unsupported asset.
TRANSPARENT_PNG = bytes.fromhex(
    "89504e470d0a1a0a0000000d49484452000000010000000108060000001f15c489"
    "0000000d49444154789c6360606060000000050001a5f645400000000049454e44ae426082")


LIST_MARKER_STYLES = {"disc": "\u2022", "circle": "\u25e6", "square": "\u25aa"}
LIST_NUMBER_STYLES = {"decimal", "decimal-leading-zero", "lower-alpha", "lower-latin", "upper-alpha",
                      "upper-latin", "lower-roman", "upper-roman"}


def roman_numeral(number: int, upper: bool) -> str:
    if number <= 0 or number >= 4000:
        return str(number)
    pairs = [(1000, "m"), (900, "cm"), (500, "d"), (400, "cd"), (100, "c"), (90, "xc"), (50, "l"),
             (40, "xl"), (10, "x"), (9, "ix"), (5, "v"), (4, "iv"), (1, "i")]
    out = ""
    for value, symbol in pairs:
        while number >= value:
            out += symbol
            number -= value
    return out.upper() if upper else out


def alphabetic_label(number: int, upper: bool) -> str:
    if number <= 0:
        return str(number)
    letters = ""
    while number > 0:
        number, rest = divmod(number - 1, 26)
        letters = chr(ord("a") + rest) + letters
    return letters.upper() if upper else letters


def list_marker_kind(raw: str, parent_tag: str, depth: int) -> str | None:
    """The marker style that a list-style value names, or the browser default for the list.

    Returns a list-style-type keyword, "none", or None when the value names nothing usable. The
    browser default is a disc, then a circle and a square for deeper nested unordered lists, and
    decimal for ordered lists."""
    for token in raw.lower().split():
        if token == "none" or token in LIST_MARKER_STYLES or token in LIST_NUMBER_STYLES:
            return token
    if parent_tag == "ol":
        return "decimal"
    return ["disc", "circle", "square"][min(depth, 2)] if depth >= 0 else "disc"


def list_marker_text(kind: str, number: int) -> str | None:
    if kind in LIST_MARKER_STYLES:
        return LIST_MARKER_STYLES[kind]
    if kind == "decimal":
        return f"{number}."
    if kind == "decimal-leading-zero":
        return f"{number:02d}."
    if kind in {"lower-alpha", "lower-latin"}:
        return alphabetic_label(number, False) + "."
    if kind in {"upper-alpha", "upper-latin"}:
        return alphabetic_label(number, True) + "."
    if kind in {"lower-roman", "upper-roman"}:
        return roman_numeral(number, kind == "upper-roman") + "."
    return None


def is_raster_asset(path: Path) -> bool:
    return path.suffix.lower() in RASTER_SUFFIXES


def raster_decodes(path: Path) -> bool:
    """True when Pillow decodes every pixel of the file. Without Pillow nothing is checked."""
    if Image is None:
        return True
    try:
        with Image.open(path) as image:
            image.load()
        return True
    except Exception:
        return False


# Formats the engine decodes itself (stb_image and nanosvg). Other formats are transcoded with Pillow, and so
# is an engine format whose EXIF orientation or color profile a browser would apply; see needs_transcode.
ENGINE_IMAGE_SUFFIXES = {".png", ".jpg", ".jpeg", ".gif", ".bmp", ".tga", ".psd", ".hdr", ".pic",
                         ".ppm", ".pgm", ".pbm", ".pnm", ".svg"}
IMPORT_RULE = re.compile(r"@import\s+(?:url\(\s*([\"']?)([^)\"']+)\1\s*\)|([\"'])([^\"']+)\3)[^;]*;")
DATA_IMAGE = re.compile(r"data:image/(png|jpeg|jpg|gif|webp|bmp|svg\+xml);base64,(.*)", re.S)
DATA_IMAGE_SUFFIX = {"png": ".png", "jpeg": ".jpg", "jpg": ".jpg", "gif": ".gif", "webp": ".webp",
                     "bmp": ".bmp", "svg+xml": ".svg"}
# Input types that the converter draws as a plain text field. Each is reported.
INPUT_TYPES_AS_TEXT = {"search", "email", "url", "tel", "number", "date", "time", "month", "week", "datetime-local"}
# Web APIs that the Kui host does not provide, checked against the prelude and bindings in engine/src/js.c.
# Each use in app.js is reported at conversion: a runtime failure in live mode, a reported gap otherwise.
UNSUPPORTED_WEB_APIS = [
    (r"\bWebSocket\b", "WebSocket"), (r"\bnew\s+Worker\s*\(", "Worker"), (r"\.dataset\b", "element.dataset"),
    (r"\.outerHTML\b", "outerHTML"), (r"\bmatchMedia\s*\(", "matchMedia()"),
    (r"\bResizeObserver\b", "ResizeObserver"), (r"\bIntersectionObserver\b", "IntersectionObserver"),
    (r"\bnew\s+URL\s*\(", "URL"),
    (r"\bIntl\.", "Intl"), (r"\bhistory\.(?:pushState|replaceState|back|forward|go)\b", "history"),
    (r"\b(?:window\.)?location\.(?:href|assign|replace|reload|hash|search|pathname)\b", "location"),
    (r"\bcrypto\.(?:randomUUID|getRandomValues|subtle)\b", "crypto"),
    (r"\b(?:alert|confirm|prompt)\s*\(", "alert, confirm and prompt"),
    (r"\bnew\s+Image\s*\(", "Image"), (r"\bindexedDB\b", "indexedDB"),
    (r"\bnew\s+(?:Blob|FormData|FileReader)\s*\(", "Blob, FormData and FileReader"),
    (r"\bnew\s+Notification\s*\(", "Notification"),
    (r"\bdataTransfer\b", "drag and drop (dataTransfer)"),
    (r"[\"'](?:dragstart|dragenter|dragover|dragleave|dragend|drop)[\"']", "drag and drop events"),
    (r"\.files\b", "file picker (input.files)"),
    (r"\.attachShadow\s*\(|\bcustomElements\.define\s*\(", "shadow DOM and custom elements"),
]


def inline_css_imports(text: str, base: Path, unsupported: list, depth: int = 0) -> str:
    """Replace each @import with the local stylesheet it names. Remote and missing imports are reported."""
    def replace(match: re.Match) -> str:
        target = match.group(2) or match.group(4) or ""
        line = text.count("\n", 0, match.start()) + 1
        if re.match(r"[a-zA-Z][a-zA-Z0-9+.-]*:|//", target):
            unsupported.append(("style.css", line, match.group(0), "remote @import is not fetched", "ignored"))
            return ""
        path = (base / target).resolve()
        if depth >= 5 or not path.is_file():
            unsupported.append(("style.css", line, match.group(0),
                                "@import file is missing or nested too deeply", "ignored"))
            return ""
        imported = path.read_text(encoding="utf-8")
        return inline_css_imports(imported, path.parent, unsupported, depth + 1) + "\n"
    return IMPORT_RULE.sub(replace, text)


def decode_data_image(url: str) -> tuple[str, bytes] | None:
    """Return the file suffix and the bytes of a base64 image data URL, or None when it is not one."""
    match = DATA_IMAGE.fullmatch(url.strip())
    if match is None:
        return None
    try:
        payload = base64.b64decode(re.sub(r"\s+", "", match.group(2)), validate=True)
    except ValueError:
        return None
    return DATA_IMAGE_SUFFIX[match.group(1)], payload


def filtered_raster_signature(source: Path, ops: list[FilterOp]) -> str:
    """Content-free identity for one source/chain pair, used in asset names."""
    digest = hashlib.sha1()
    digest.update(str(source.resolve()).encode("utf-8", "surrogateescape"))
    digest.update(b"\0")
    for op in ops:
        digest.update(f"{op.kind}({op.amount!r});".encode("utf-8"))
    return digest.hexdigest()[:12]


def raster_keeps_alpha(image) -> bool:
    """Whether the source image carries transparency that must survive."""
    return (image.mode in {"RGBA", "LA", "PA", "RGBa", "La"} or
            "transparency" in image.info)


EXIF_ORIENTATION_TAG = 0x0112
# Levels of the sample grid that decides whether an embedded profile is sRGB; see profile_is_srgb.
SRGB_GRID_LEVELS = (0, 32, 64, 96, 128, 160, 192, 224, 255)


def flattened_pixels(image):
    """Every pixel of `image` as a tuple. Pillow deprecates `getdata`, and `get_flattened_data` replaces it where it exists."""
    if hasattr(image, "get_flattened_data"):
        return image.get_flattened_data()
    return image.getdata()


def exif_orientation(image) -> int:
    """The EXIF orientation tag, or 1 (upright) when the image has none or the tag cannot be read."""
    try:
        return int(image.getexif().get(EXIF_ORIENTATION_TAG, 1))
    except Exception:
        return 1


@functools.lru_cache(maxsize=64)
def profile_is_srgb(profile: bytes) -> bool:
    """True when converting to sRGB moves no sample color by more than one code value.

    The samples form a grid of nine levels per channel, so a profile that differs only in the saturated
    corners still fails. A profile that passes needs no conversion, so an sRGB JPEG or PNG keeps its
    engine path instead of becoming a PNG copy.
    """
    if Image is None or ImageChops is None or ImageCms is None:
        return False
    try:
        grid = Image.new("RGB", (len(SRGB_GRID_LEVELS) ** 3, 1))
        grid.putdata(list(itertools.product(SRGB_GRID_LEVELS, repeat=3)))
        converted = ImageCms.profileToProfile(grid, ImageCms.ImageCmsProfile(io.BytesIO(profile)),
                                              ImageCms.createProfile("sRGB"), outputMode="RGB")
    except (OSError, ValueError, ImageCms.PyCMSError):
        return False
    return max(high for _, high in ImageChops.difference(grid, converted).getextrema()) <= 1


def raster_needs_normalizing(image) -> bool:
    """True when a browser would draw other pixels than the stored values the engine reads.

    A browser turns an image by its EXIF orientation and converts an embedded profile to sRGB. The engine
    does neither, so such an image needs a normalized PNG copy.
    """
    if exif_orientation(image) != 1:
        return True
    profile = image.info.get("icc_profile")
    return bool(profile) and not profile_is_srgb(bytes(profile))


def file_needs_normalizing(path: Path) -> bool:
    """Probe the header of an engine-readable image file for an orientation or a profile.

    A file Pillow cannot open returns False. The engine decides those formats itself and reports the bytes
    it cannot read.
    """
    if Image is None:
        return False
    try:
        with Image.open(path) as image:
            return raster_needs_normalizing(image)
    except Exception:
        return False


# CICP (primaries, transfer) pairs that a browser draws as sRGB. Unspecified code points count as sRGB.
SRGB_CICP = {(1, 13), (1, 2), (2, 13), (2, 2)}


def avif_color_signals(data: bytes) -> tuple[int, int] | None:
    """The (primaries, transfer) code points of the first `nclx` color box, or None.

    AVIF and HEIF signal color with CICP code points in a `colr` box when the file has no ICC profile.
    Pillow does not expose them, so the converter reads the box itself.
    """
    start = data.find(b"colr")
    while start != -1:
        if data[start + 4:start + 8] == b"nclx" and start + 12 <= len(data):
            return struct.unpack(">HH", data[start + 8:start + 12])
        start = data.find(b"colr", start + 1)
    return None


def normalized_raster(image, keep_alpha: bool):
    """The pixels a browser shows for `image`: EXIF orientation applied, any profile converted to sRGB.

    Returns RGBA when `keep_alpha`, otherwise RGB, and a note for a step that could not run. The stored
    values are kept for that step, and the caller reports the note.
    """
    mode = "RGBA" if keep_alpha else "RGB"
    profile = image.info.get("icc_profile")
    if exif_orientation(image) != 1:
        image = ImageOps.exif_transpose(image)
    if image.mode == "CMYK":
        return image.convert(mode), "CMYK pixels are converted without their profile; colors may differ"
    pixels = image.convert(mode)
    if not profile or profile_is_srgb(bytes(profile)):
        return pixels, None
    if ImageCms is None:
        return pixels, "embedded color profile needs Pillow with littlecms2; stored values are drawn"
    try:
        converted = ImageCms.profileToProfile(pixels, ImageCms.ImageCmsProfile(io.BytesIO(bytes(profile))),
                                              ImageCms.createProfile("sRGB"), outputMode=mode)
    except (OSError, ValueError, ImageCms.PyCMSError) as error:
        return pixels, f"embedded color profile could not be converted ({error}); stored values are drawn"
    return converted, None


def filter_raster_pixels(image, ops: list[FilterOp]):
    """Apply the CSS filter chain to every pixel of one Pillow image.

    The math is the same as `apply_filter`: sRGB encoded channel values,
    clamped after every function, alpha untouched, and a fully transparent
    source pixel keeps its invisible RGB sentinel.  The vectorised path is
    checked against `apply_filter` by the raster filter tests.
    """
    if Image is None:
        raise RuntimeError("Pillow is required to filter raster assets; install "
                           "tools/web2kui/requirements.txt with the Python that runs web2kui")
    source = image.convert("RGBA")
    try:
        import numpy as np
    except Exception:
        np = None
    if np is not None:
        values = np.asarray(source, dtype=np.float64)
        alpha = values[..., 3]
        rgb = values[..., :3] / 255.0
        for op in ops:
            matrix, offset = filter_matrix(op)
            red = rgb[..., 0] * matrix[0][0] + rgb[..., 1] * matrix[0][1] + rgb[..., 2] * matrix[0][2] + offset[0]
            green = rgb[..., 0] * matrix[1][0] + rgb[..., 1] * matrix[1][1] + rgb[..., 2] * matrix[1][2] + offset[1]
            blue = rgb[..., 0] * matrix[2][0] + rgb[..., 1] * matrix[2][1] + rgb[..., 2] * matrix[2][2] + offset[2]
            rgb = np.stack((red, green, blue), axis=-1)
            # Chromium clamps after each function, not only at the end.
            np.clip(rgb, 0.0, 1.0, out=rgb)
        # The epsilon matches apply_filter's half-value rounding.
        channels = np.clip(np.floor(rgb * 255.0 + 0.5 + 1e-9), 0.0, 255.0)
        filtered = np.empty(values.shape, dtype=np.uint8)
        filtered[..., :3] = channels.astype(np.uint8)
        filtered[..., 3] = alpha.astype(np.uint8)
        transparent = alpha == 0
        if transparent.any():
            filtered[..., :3][transparent] = values[..., :3][transparent].astype(np.uint8)
        return Image.fromarray(filtered, "RGBA")
    output = []
    for red, green, blue, alpha_value in flattened_pixels(source):
        color = apply_filter((red << 24) | (green << 16) | (blue << 8) | alpha_value, ops)
        output.append(((color >> 24) & 0xFF, (color >> 16) & 0xFF,
                       (color >> 8) & 0xFF, color & 0xFF))
    filtered = Image.new("RGBA", source.size)
    filtered.putdata(output)
    return filtered


def filter_raster_asset(source: Path, dest: Path, ops: list[FilterOp]) -> str | None:
    """Write a filtered PNG copy of `source`, preserving dimensions and alpha.

    The source is only read. Its EXIF orientation is applied and an embedded profile is converted to sRGB
    first, so the filter runs on the values a browser would show. The return value names a step that could
    not run, or is None.
    """
    if Image is None:
        raise RuntimeError("Pillow is required to filter raster assets; install "
                           "tools/web2kui/requirements.txt with the Python that runs web2kui")
    with Image.open(source) as image:
        image.load()
        keep_alpha = raster_keeps_alpha(image)
        normalized, note = normalized_raster(image, keep_alpha)
        filtered = filter_raster_pixels(normalized, ops)
    output = filtered if keep_alpha else filtered.convert("RGB")
    dest.parent.mkdir(parents=True, exist_ok=True)
    output.save(dest, format="PNG")
    return note


CSS_CURSORS = {
    "pointer": 1, "text": 2, "crosshair": 3, "move": 4,
    "ns-resize": 5, "ew-resize": 6, "not-allowed": 7, "grab": 8,
    "grabbing": 8, "default": 9, "auto": 9, "help": 9,
    "wait": 10, "progress": 11, "nwse-resize": 12, "nesw-resize": 13,
    "n-resize": 14, "e-resize": 15, "se-resize": 16, "s-resize": 17,
    "sw-resize": 18, "w-resize": 19, "row-resize": 5, "col-resize": 6,
    "all-scroll": 4, "zoom-in": 3, "zoom-out": 3, "none": 20,
}
CURSOR_URL = re.compile(r"url\(\s*['\"]?([^'\"\)]+)['\"]?\s*\)", re.IGNORECASE)


def cursor_asset(source: Path, out: Path, value: str):
    match = CURSOR_URL.search(value)
    if not match:
        return None
    raw = match.group(1).strip()
    path = (source / raw).resolve()
    if not path.is_file():
        return None
    import hashlib
    digest = hashlib.sha1(path.read_bytes()).hexdigest()[:10]
    dest = out / "assets" / (digest + path.suffix.lower())
    dest.parent.mkdir(parents=True, exist_ok=True)
    if not dest.exists():
        dest.write_bytes(path.read_bytes())
    rest = value[match.end():]
    hotspot = [float(number) for number in re.findall(r"-?[0-9.]+", rest)[:2]]
    return (os.path.relpath(dest, ROOT), hotspot + [0.0] * (2 - len(hotspot)))



_VIEWPORT_WIDTH = 0.0
_VIEWPORT_HEIGHT = 0.0
_ROOT_FONT_SIZE = 16.0
_ROOT_LINE_HEIGHT = 19.2


def set_length_viewport(width: float, height: float) -> None:
    global _VIEWPORT_WIDTH, _VIEWPORT_HEIGHT
    _VIEWPORT_WIDTH = max(0.0, float(width))
    _VIEWPORT_HEIGHT = max(0.0, float(height))


def set_length_font_context(font_size: float, line_height: float) -> None:
    global _ROOT_FONT_SIZE, _ROOT_LINE_HEIGHT
    _ROOT_FONT_SIZE = max(1.0, float(font_size))
    _ROOT_LINE_HEIGHT = max(1.0, float(line_height))


def split_arguments(text: str) -> list[str]:
    """Split a CSS function's arguments on commas that sit outside nested parentheses."""
    parts: list[str] = []
    depth = 0
    current: list[str] = []
    for char in text:
        if char == "(":
            depth += 1
        elif char == ")":
            depth -= 1
        if char == "," and depth == 0:
            parts.append("".join(current).strip())
            current = []
        else:
            current.append(char)
    parts.append("".join(current).strip())
    return parts


def parse_length(value: str, basis: float | None = None) -> float | None:
    value = value.strip().lower()
    for name in ("min", "max", "clamp"):
        if value.startswith(name + "(") and value.endswith(")"):
            values = [parse_length(argument, basis) for argument in split_arguments(value[len(name) + 1:-1])]
            if not values or any(item is None for item in values):
                return None
            if name == "min":
                return min(values)
            if name == "max":
                return max(values)
            if len(values) != 3:
                return None
            return max(values[0], min(values[1], values[2]))
    if value.startswith("calc(") and value.endswith(")"):
        inner = value[5:-1]
        tokens = re.findall(r"[0-9.]+(?:[a-z]+|%)?|[()*/+-]", inner)
        position = 0
        def peek() -> str | None:
            return tokens[position] if position < len(tokens) else None
        def take() -> str:
            nonlocal position
            token = tokens[position]
            position += 1
            return token
        def factor() -> float | None:
            token = peek()
            if token is None:
                return None
            if token == "(":
                take()
                result = expression()
                if peek() == ")":
                    take()
                return result
            if token in {"+", "-"}:
                take()
                number = factor()
                return None if number is None else (-number if token == "-" else number)
            take()
            if re.fullmatch(r"[0-9.]+%", token):
                if basis is None:
                    return None
                return basis * float(token[:-1]) / 100.0
            if re.fullmatch(r"[0-9.]+", token):
                return float(token)
            return parse_length(token, basis)
        def term() -> float | None:
            left = factor()
            while peek() in {"*", "/"}:
                operator = take()
                right = factor()
                if left is None or right is None:
                    return None
                left = left * right if operator == "*" else (left / right if right else None)
            return left
        def expression() -> float | None:
            left = term()
            while peek() in {"+", "-"}:
                operator = take()
                right = term()
                if left is None or right is None:
                    return None
                left = left + right if operator == "+" else left - right
            return left
        result = expression()
        return result if position == len(tokens) else None
    if value.startswith(("min(", "max(", "clamp(")) and value.endswith(")"):
        name = value.split("(", 1)[0]
        inner = value[value.index("(") + 1:-1]
        parts, depth, start = [], 0, 0
        for index, char in enumerate(inner):
            if char == "(":
                depth += 1
            elif char == ")":
                depth -= 1
            elif char == "," and depth == 0:
                parts.append(inner[start:index])
                start = index + 1
        parts.append(inner[start:])
        numbers = [parse_length(part, basis) for part in parts]
        if numbers and all(number is not None for number in numbers):
            if name == "min":
                return min(number for number in numbers if number is not None)
            if name == "max":
                return max(number for number in numbers if number is not None)
            if len(numbers) >= 3 and all(number is not None for number in numbers[:3]):
                low, preferred, high = numbers[0], numbers[1], numbers[2]
                return max(low, min(preferred, high))  # type: ignore[type-var]
        return None
    match = re.match(r"^(-?[0-9.]+)(px|rem|em|pt|pc|in|cm|mm|q|vw|vh|vmin|vmax|ch|ex|cqw|cqh|cqi|cqb|cqmin|cqmax|lh|rlh|cap|ic|rcap|ric|%)?$", value)
    if match:
        number = float(match.group(1))
        unit = match.group(2) or "px"
        if unit == "%":
            return number * basis / 100.0 if basis is not None else None
        if unit == "vw":
            number *= _VIEWPORT_WIDTH / 100.0
        elif unit == "vh":
            number *= _VIEWPORT_HEIGHT / 100.0
        elif unit == "vmin":
            number *= min(_VIEWPORT_WIDTH, _VIEWPORT_HEIGHT) / 100.0
        elif unit == "vmax":
            number *= max(_VIEWPORT_WIDTH, _VIEWPORT_HEIGHT) / 100.0
        elif unit in ("cqw", "cqi"):
            number *= _VIEWPORT_WIDTH / 100.0
        elif unit in ("cqh", "cqb"):
            number *= _VIEWPORT_HEIGHT / 100.0
        elif unit == "cqmin":
            number *= min(_VIEWPORT_WIDTH, _VIEWPORT_HEIGHT) / 100.0
        elif unit == "cqmax":
            number *= max(_VIEWPORT_WIDTH, _VIEWPORT_HEIGHT) / 100.0
        elif unit in ("ch", "ex"):
            number *= _ROOT_FONT_SIZE * 0.5
        elif unit in ("lh", "rlh"):
            number *= _ROOT_LINE_HEIGHT
        elif unit in ("ic", "ric"):
            number *= _ROOT_FONT_SIZE
        elif unit in ("cap", "rcap"):
            number *= _ROOT_FONT_SIZE * 0.7
        elif unit == "rem" or unit == "em":
            number *= 16.0
        elif unit == "pt":
            number *= 96.0 / 72.0
        elif unit == "pc":
            number *= 16.0
        elif unit == "in":
            number *= 96.0
        elif unit == "cm":
            number *= 96.0 / 2.54
        elif unit == "mm":
            number *= 96.0 / 25.4
        elif unit == "q":
            number *= 96.0 / 101.6
        return number
    return None


FORM_BORDER_BOX = {"button", "input", "select", "textarea"}


def uses_content_box(tag: str, style: Style) -> bool:
    return tag not in FORM_BORDER_BOX and style.get("box-sizing", "").strip() != "border-box"


def resolved_limit(style: Style, name: str, basis: float | None) -> float | None:
    raw = style.get(name, "").strip()
    parsed = parse_length(raw, basis)
    if parsed is None and raw.endswith("%") and basis:
        try:
            parsed = basis * float(raw[:-1]) / 100.0
        except ValueError:
            parsed = None
    return parsed


def html_number(text: str | None) -> float | None:
    """Return the finite number that an HTML attribute holds, or None when it holds no such number."""
    if text is None:
        return None
    try:
        number = float(text.strip())
    except ValueError:
        return None
    return number if math.isfinite(number) else None


def first_length(style: Style, *names: str) -> float | None:
    for name in names:
        value = style.get(name)
        if value:
            parsed = parse_length(value)
            if parsed is not None:
                return parsed
    return None


def percent_radius(style: Style) -> tuple[float, float] | None:
    raw = style.get("border-radius", "").strip().split("/", 1)[0].strip()
    if not raw:
        return None
    tokens = raw.split()
    if not tokens or any(not token.endswith("%") for token in tokens):
        return None
    try:
        values = [float(token[:-1]) / 100.0 for token in tokens]
    except ValueError:
        return None
    if len(values) == 1:
        value = values[0]
    elif len(values) == 4 and max(values) - min(values) < 1e-9:
        value = values[0]
    else:
        return None
    if value <= 0.0:
        return None
    return min(value, 0.5), min(value, 0.5)


def outline_width_of(style: Style) -> float:
    """The outline width the engine draws: 0 when there is no outline or its width is zero."""
    outline_value = style.get("outline", "").strip().lower()
    if not outline_value or outline_value == "none":
        return 0.0
    width = parse_length(style.get("outline-width", ""))
    if width is None:
        for token in outline_value.split():
            parsed = parse_length(token)
            if parsed is not None and parsed > 0:
                width = parsed
                break
    return width if width is not None and width > 0 else 0.0


def native_gradient_layer(style: Style) -> bool:
    """Whether the background is one linear or radial gradient that the engine draws itself.

    The engine's gradient ellipse covers exactly these two kinds, so only they take a
    percentage radius; conic and repeating gradients keep their own paths.
    """
    background = style.get("background-image") or style.get("background") or ""
    layers = paint_layers(background)
    if len(layers) != 1 or layers[0][0] not in {"linear", "radial"} or background_url(style) is not None:
        return False
    return gradient_multi(style) is not None or gradient(style) is not None


def slash_corner_fractions(text: str) -> list[float] | None:
    """Percentage fractions for the four corners of one side of a slash radius, in CSS order."""
    tokens = text.split()
    if not tokens or len(tokens) > 4 or any(not token.endswith("%") for token in tokens):
        return None
    values = []
    for token in tokens:
        try:
            value = float(token[:-1]) / 100.0
        except ValueError:
            return None
        if not math.isfinite(value) or value < 0.0:
            return None
        values.append(value)
    if len(values) == 1:
        return values * 4
    if len(values) == 2:
        return [values[0], values[1], values[0], values[1]]
    if len(values) == 3:
        return [values[0], values[1], values[2], values[1]]
    return values


def slash_corner_radii(raw: str, width: float, height: float) -> tuple[float, float, float, float] | None:
    """Circular corner radii for a percentage slash shorthand, in CSS corner order.

    Each corner's horizontal radius resolves against the width and its vertical
    radius against the height. The smaller one is kept, so the circle stays
    inside the elliptical corner it stands in for.
    """
    horizontal_text, _, vertical_text = raw.partition("/")
    horizontal = slash_corner_fractions(horizontal_text)
    vertical = slash_corner_fractions(vertical_text)
    if horizontal is None or vertical is None:
        return None
    return tuple(min(width * h, height * v) for h, v in zip(horizontal, vertical))


def slash_percent_radius(style: Style) -> tuple[tuple[float, float] | None, str | None]:
    """Resolve a slash-form border-radius into one horizontal/vertical pair.

    The engine stores uniform percentages as radiusPercentX/Y, which is enough
    for every corner only when both sides of the slash expand to one value.
    Returns (None, None) when the declaration has no slash, the shared pair
    when it is representable, and (None, reason) when it is not.
    """
    raw = style.get("border-radius", "").strip()
    if "/" not in raw:
        return None, None
    parts = raw.split("/")
    if len(parts) != 2:
        return None, "slash syntax needs one horizontal and one vertical list"
    horizontal_text, vertical_text = parts[0].strip(), parts[1].strip()
    if not horizontal_text or not vertical_text:
        return None, "slash syntax needs values on both sides"

    horizontal = slash_corner_fractions(horizontal_text)
    vertical = slash_corner_fractions(vertical_text)
    if horizontal is None or vertical is None:
        return None, "only percentage slash radii are converted"
    if max(horizontal) - min(horizontal) > 1e-9 or max(vertical) - min(vertical) > 1e-9:
        return None, "only uniform slash percentages are converted"
    # A zero radius on either axis squares every corner; do not drive the
    # engine's ellipse path with a zero axis.
    if horizontal[0] <= 0.0 or vertical[0] <= 0.0:
        return (0.0, 0.0), None
    return (min(horizontal[0], 0.5), min(vertical[0], 0.5)), None


def radius_length(style: Style, width: float | None, height: float | None) -> float:
    raw, _, vertical_raw = style.get("border-radius", "").strip().partition("/")
    raw = raw.strip()
    if not raw:
        return 0.0
    token = raw if raw.lower().startswith(("calc(", "min(", "max(", "clamp(")) else raw.split()[0]
    if token.endswith("%"):
        vertical_token = vertical_raw.split()[0] if vertical_raw.split() else token
        if width and height and vertical_token.endswith("%"):
            # Each axis of a percentage radius resolves against its own side. A scalar
            # radius can only be a circle, so the smaller axis is used.
            try:
                return min(width * float(token[:-1]) / 100.0,
                           height * float(vertical_token[:-1]) / 100.0)
            except ValueError:
                return 0.0
        basis = min(width, height) if width and height else (width or height)
        if basis:
            try:
                return basis * float(token[:-1]) / 100.0
            except ValueError:
                return 0.0
        return 0.0
    return first_length(style, "border-radius") or 0.0


def corner_radii(style: Style, width: float | None, height: float | None) -> tuple[float, float, float, float] | None:
    names = ("border-top-left-radius", "border-top-right-radius",
             "border-bottom-right-radius", "border-bottom-left-radius")
    raw_shorthand = style.get("border-radius", "").strip()
    if "/" in raw_shorthand and width and height and not any(style.get(name).strip() for name in names):
        slashed = slash_corner_radii(raw_shorthand, width, height)
        if slashed is not None:
            return slashed
    basis = min(width, height) if width and height else (width or height)
    def parse(value: str) -> float | None:
        value = value.strip().split()[0] if value.strip() else ""
        if value.endswith("%") and basis:
            try:
                return basis * float(value[:-1]) / 100.0
            except ValueError:
                return None
        return parse_length(value)
    shorthand = style.get("border-radius", "").strip()
    shorthand = shorthand.split("/", 1)[0].strip()
    tokens = ([shorthand] if shorthand.lower().startswith(("calc(", "min(", "max(", "clamp("))
              else shorthand.split())
    values: list[float] = [0.0, 0.0, 0.0, 0.0]
    if tokens:
        parsed = [parse(token) for token in tokens]
        if all(value is not None for value in parsed):
            numbers = [float(value) for value in parsed if value is not None]
            if len(numbers) == 1:
                values = numbers * 4
            elif len(numbers) == 2:
                values = [numbers[0], numbers[1], numbers[0], numbers[1]]
            elif len(numbers) == 3:
                values = [numbers[0], numbers[1], numbers[2], numbers[1]]
            else:
                values = numbers[:4]
    explicit = False
    for index, name in enumerate(names):
        raw = style.get(name).strip()
        if raw:
            parsed = parse(raw)
            if parsed is not None:
                values[index] = parsed
                explicit = True
    if not tokens and not explicit:
        return None
    if not explicit and all(abs(value - values[0]) < 1e-6 for value in values):
        return None
    return tuple(values)


TRANSLATE_FUNCTION = re.compile(r"translate(X|Y|3d)?\(\s*((?:[^()]|\([^()]*\))*)\)", re.IGNORECASE)


def split_function_args(body: str) -> list[str]:
    parts: list[str] = []
    depth = 0
    start = 0
    for index, char in enumerate(body):
        if char == "(":
            depth += 1
        elif char == ")":
            depth = max(0, depth - 1)
        elif depth == 0 and char in ", \t\n":
            part = body[start:index].strip()
            if part:
                parts.append(part)
            start = index + 1
    tail = body[start:].strip()
    if tail:
        parts.append(tail)
    return parts


GRID_REPEAT = re.compile(r"repeat\(\s*([0-9]+)\s*,", re.IGNORECASE)


def svg_color(value: str, color: str) -> str:
    return value.replace("currentColor", color).replace("currentcolor", color)


def force_dimensions(expr: str, width: float | None, height: float | None) -> str:
    if width is None and height is None:
        return expr
    split = expr.find(", children = [")
    if split < 0:
        split = expr.rfind(")")
        if split < 0:
            return expr
    head, tail = expr[:split], expr[split:]
    if width is not None:
        head = re.sub(r",?\s*width = [^,]+", "", head)
    if height is not None:
        head = re.sub(r",?\s*height = [^,]+", "", head)
    extra = []
    if width is not None:
        extra.append(f"width = {width:.1f}")
    if height is not None:
        extra.append(f"height = {height:.1f}")
    return head + ", " + ", ".join(extra) + tail


SVG_TAG_CASE = {"lineargradient": "linearGradient", "radialgradient": "radialGradient",
                "clippath": "clipPath", "textpath": "textPath", "foreignobject": "foreignObject"}
SVG_ATTR_CASE = {"viewbox": "viewBox", "gradientunits": "gradientUnits",
                 "gradienttransform": "gradientTransform", "patternunits": "patternUnits",
                 "clippathunits": "clipPathUnits", "preserveaspectratio": "preserveAspectRatio",
                 "stddeviation": "stdDeviation", "markerwidth": "markerWidth",
                 "markerheight": "markerHeight", "refx": "refX", "refy": "refY"}


SVG_COLOR_ATTRIBUTES = {"fill", "stroke", "stop-color", "flood-color",
                        "lighting-color", "color"}


def filter_svg_value(name: str, value: str, ops: list[FilterOp]) -> str:
    """Transform one SVG attribute value under a CSS filter chain."""
    lowered = name.lower()
    if lowered in SVG_COLOR_ATTRIBUTES:
        parsed = parse_color(value)
        if parsed is not None:
            return css_color_literal(apply_filter(parsed, ops))
        return value
    if lowered == "style":
        parts = []
        for declaration in value.split(";"):
            if ":" not in declaration:
                parts.append(declaration)
                continue
            prop, raw = declaration.split(":", 1)
            if prop.strip().lower() in SVG_COLOR_ATTRIBUTES:
                parsed = parse_color(raw.strip())
                if parsed is not None:
                    raw = css_color_literal(apply_filter(parsed, ops))
            parts.append(f"{prop}:{raw}")
        return ";".join(parts)
    return value


def use_placement(use: Element, symbol: Element, outer: Element) -> str:
    """Attributes that place a <use> of a <symbol> inside the outer SVG.

    The symbol's viewBox maps into the use's x, y, width and height with the default
    preserveAspectRatio (xMidYMid meet). A missing width or height is 100% of the outer
    viewport, taken here from the outer viewBox. The use's opacity applies to its group.
    Without a viewBox on the symbol, the use's x and y still move the content.
    Clipping to the use viewport is not emitted.
    """
    def length(value: str | None, default: float) -> float:
        match = re.fullmatch(r"\s*(-?[0-9]*\.?[0-9]+)(?:px)?\s*", value or "")
        return float(match.group(1)) if match else default

    def view_box(node: Element) -> list[float] | None:
        parts = re.split(r"[\s,]+", node.attr("viewbox").strip())
        if len(parts) != 4:
            return None
        try:
            return [float(part) for part in parts]
        except ValueError:
            return None

    attrs: list[str] = []
    symbol_box = view_box(symbol)
    x = length(use.attr("x"), 0.0)
    y = length(use.attr("y"), 0.0)
    if symbol_box is not None and symbol_box[2] > 0 and symbol_box[3] > 0:
        vx, vy, vw, vh = symbol_box
        outer_box = view_box(outer)
        outer_w = outer_box[2] if outer_box else vw
        outer_h = outer_box[3] if outer_box else vh
        width = length(use.attr("width"), outer_w)
        height = length(use.attr("height"), outer_h)
        scale = min(width / vw, height / vh)
        tx = x + (width - vw * scale) / 2 - vx * scale
        ty = y + (height - vh * scale) / 2 - vy * scale
        if abs(scale - 1) > 1e-9 or abs(tx) > 1e-9 or abs(ty) > 1e-9:
            attrs.append(f'transform="translate({tx:g} {ty:g}) scale({scale:g})"')
    elif x or y:
        attrs.append(f'transform="translate({x:g} {y:g})"')
    opacity = (use.attr("opacity") or "").strip()
    if opacity:
        attrs.append(f'opacity="{opacity}"')
    return " " + " ".join(attrs) if attrs else ""


def serialize_svg(element: Element, color: str, symbols: dict[str, Element] | None = None,
                  decorate: bool = True, raster_scale: float = 1.0,
                  filter_ops: list[FilterOp] | None = None) -> str:
    symbols = symbols or {}
    def has_filled_shape(node: Element) -> bool:
        fill = (node.attr("fill") or "").strip().lower()
        if fill and fill not in {"none", "transparent"}:
            return True
        return any(has_filled_shape(child) for child in node.children if isinstance(child, Element))
    filled = has_filled_shape(element)
    current_color = color
    if filter_ops:
        parsed_color = parse_color(color)
        if parsed_color is not None:
            color = css_color_literal(apply_filter(parsed_color, filter_ops))
    def emit(node: Element) -> str:
        if node.tag == "use":
            href = node.attr("href") or node.attr("xlink:href") or ""
            symbol = symbols.get(href.lstrip("#"))
            if symbol is not None:
                body = "".join(emit(child) for child in symbol.children if isinstance(child, Element))
                return f"<g{use_placement(node, symbol, element)}>{body}</g>"
            return ""
        if node.tag.lower() in SVG_NOT_EMITTED:
            return ""
        attrs_list = []
        gradient_coords = {"x1", "y1", "x2", "y2", "cx", "cy", "r", "fx", "fy"}
        for name in node.attrs:
            value = svg_color(node.attr(name), current_color)
            if filter_ops:
                value = filter_svg_value(name, value, filter_ops)
            if (node.tag.lower() in {"lineargradient", "radialgradient"} and name in gradient_coords and
                    re.fullmatch(r"-?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)", value.strip())):
                value = f"{float(value) * 100:g}%"
            fixed_name = SVG_ATTR_CASE.get(name.lower(), name)
            if (raster_scale != 1.0 and node.tag.lower() == "svg" and "viewbox" in node.attrs and
                    fixed_name in {"width", "height"} and
                    re.fullmatch(r"[0-9.]+", value.strip())):
                value = f"{float(value) * raster_scale:g}"
            attrs_list.append(f'{fixed_name}="{value}"')
        attrs = " ".join(attrs_list)
        if node.tag == "svg":
            if "xmlns" not in node.attrs:
                attrs += ' xmlns="http://www.w3.org/2000/svg"'
            if decorate and not filled:
                attrs += f' fill="none" stroke="{color}" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round"'
            elif filter_ops:
                # SVG's initial fill is black.  Make the default explicit and
                # filtered for shapes that do not declare a fill of their own.
                has_fill = (any(name.lower() == "fill" for name in node.attrs) or
                            "fill" in (node.attr("style") or "").lower())
                if not has_fill:
                    attrs += f' fill="{css_color_literal(apply_filter(0x000000FF, filter_ops))}"'
            body = "".join(emit(child) for child in node.children if isinstance(child, Element))
            return f"<svg {attrs}>{body}</svg>"
        tag = SVG_TAG_CASE.get(node.tag.lower(), node.tag)
        if not node.children:
            return f"<{tag} {attrs}/>"
        body = "".join(emit(child) for child in node.children if isinstance(child, Element))
        return f"<{tag} {attrs}>{body}</{tag}>"
    return emit(element)


# Lowercase tags whose contents nanosvg would draw in place. nanosvg skips nothing outside <defs>, so the
# serializer leaves these out: a <use> of a symbol is inlined, and the effect elements are reported at the
# attribute that refers to them.
SVG_NOT_EMITTED = {"symbol", "mask", "clippath", "pattern", "marker", "filter"}
# Lowercase tags that define things without drawing them. A <svg> made of these alone is a sprite library.
SVG_DEFINITION_TAGS = SVG_NOT_EMITTED | {"defs", "style", "title", "desc", "metadata", "lineargradient",
                                         "radialgradient", "stop"}
# Lowercase tags that nanosvg does not draw, with the reason and fallback for each report row.
SVG_UNDRAWN_ELEMENTS = {
    "text": ("SVG text is not drawn by nanosvg", "dropped"),
    "image": ("an image inside SVG is not decoded by nanosvg", "skipped"),
    "foreignobject": ("HTML inside SVG is not translated", "skipped"),
    "animate": ("SMIL animation is not run", "ignored"),
    "animatetransform": ("SMIL animation is not run", "ignored"),
    "animatemotion": ("SMIL animation is not run", "ignored"),
    "set": ("SMIL animation is not run", "ignored"),
}
# Attributes that refer to an effect nanosvg does not apply. Any value other than none is a gap.
SVG_EFFECT_ATTRIBUTES = {
    "mask": ("SVG masks are not applied by nanosvg", "unmasked"),
    "clip-path": ("SVG clip paths are not applied by nanosvg", "unclipped"),
    "filter": ("SVG filters are not applied by nanosvg", "unfiltered"),
    "marker-start": ("SVG markers are not drawn by nanosvg", "unmarked"),
    "marker-mid": ("SVG markers are not drawn by nanosvg", "unmarked"),
    "marker-end": ("SVG markers are not drawn by nanosvg", "unmarked"),
}


def parse_svg_root(path: Path) -> Element | None:
    """The outermost <svg> element of an SVG file, or None when it cannot be read or has none."""
    parser = TreeParser()
    try:
        parser.feed(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeDecodeError):
        return None
    return next((child for child in parser.root.children
                 if isinstance(child, Element) and child.tag.lower() == "svg"), None)


def svg_elements_by_id(root: Element) -> dict[str, Element]:
    """Every element under root that has an id, keyed by that id. The first in document order wins."""
    found: dict[str, Element] = {}

    def walk(node: Element) -> None:
        identifier = node.attr("id")
        if identifier:
            found.setdefault(identifier, node)
        for child in node.children:
            if isinstance(child, Element):
                walk(child)

    walk(root)
    return found


def svg_symbol_table(root: Element) -> dict[str, Element]:
    """The <symbol> elements under root, keyed by id, for serialize_svg to inline."""
    return {key: node for key, node in svg_elements_by_id(root).items() if node.tag.lower() == "symbol"}


def svg_gap_rows(root: Element, file: str, symbols: dict[str, Element]) -> list[tuple[str, int, str, str, str]]:
    """REPORT.md rows for the SVG constructs under root that nanosvg does not draw.

    serialize_svg inlines a <use> only when its target is in `symbols`; every other <use> is dropped.
    """
    rows: list[tuple[str, int, str, str, str]] = []
    targets = svg_elements_by_id(root)

    def walk(node: Element) -> None:
        name = node.tag.lower()
        if name in SVG_UNDRAWN_ELEMENTS:
            reason, fallback = SVG_UNDRAWN_ELEMENTS[name]
            rows.append((file, node.line, f"<{name}>", reason, fallback))
            return
        if name == "use":
            href = (node.attr("href") or node.attr("xlink:href") or "").strip()
            if symbols.get(href.lstrip("#")) is None:
                rows.append((file, node.line, f'<use href="{href}">',
                             "use of a non-symbol element is not inlined; nanosvg does not draw use", "dropped"))
            return
        for attribute, (reason, fallback) in SVG_EFFECT_ATTRIBUTES.items():
            value = (node.attr(attribute) or "").strip()
            if value and value.lower() != "none":
                rows.append((file, node.line, f'{attribute}="{value}"', reason, fallback))
        for attribute in ("fill", "stroke"):
            value = (node.attr(attribute) or "").strip()
            match = re.fullmatch(r"url\(\s*#([^)\s]+)\s*\)", value)
            target = targets.get(match.group(1)) if match else None
            if target is not None and target.tag.lower() == "pattern":
                rows.append((file, node.line, f'{attribute}="{value}"',
                             "pattern paint is not drawn by nanosvg", "unpainted"))
        for child in node.children:
            if isinstance(child, Element):
                walk(child)

    walk(root)
    return rows


def descendant_text(element: Element) -> str:
    parts: list[str] = []
    for child in element.children:
        if isinstance(child, Element):
            if child.tag not in {"svg", "path", "circle", "rect", "line", "polyline", "polygon", "use", "defs", "symbol"}:
                parts.append(descendant_text(child))
        else:
            parts.append(str(child))
    return " ".join(part.strip() for part in parts if part and part.strip()).strip()


def auto_track_count(style: Style, available: float | None) -> int:
    value = style.get("grid-template-columns", "").strip()
    match = re.search(r"repeat\(\s*auto-(?:fit|fill)\s*,\s*minmax\(\s*([0-9.]+)px", value, re.IGNORECASE)
    if not match or not available or available <= 0:
        return 0
    minimum = float(match.group(1))
    gap = gap_length(style, "row")
    if minimum <= 0:
        return 0
    return max(1, int((available + gap) // (minimum + gap)))


def gap_length(style: Style, direction: str = "row",
               basis_width: float | None = None, basis_height: float | None = None) -> float:
    def length(part: str, basis: float | None) -> float | None:
        parsed = parse_length(part, basis)
        if parsed is None and basis and part.endswith("%"):
            try:
                parsed = basis * float(part[:-1]) / 100.0
            except ValueError:
                parsed = None
        return parsed
    raw = style.get("gap", "").strip()
    tokens = ([raw] if raw.lower().startswith(("calc(", "min(", "max(", "clamp("))
              else raw.split())
    parts = [length(part, basis_height) for part in tokens] if raw else []
    row_gap = parts[0] if parts and parts[0] is not None else 0.0
    column_gap = length(tokens[1], basis_width) if len(tokens) > 1 else row_gap
    if column_gap is None:
        column_gap = row_gap
    named_row = first_length(style, "row-gap")
    if named_row is None and basis_height:
        raw_row = style.get("row-gap", "").strip()
        if raw_row.endswith("%"):
            named_row = length(raw_row, basis_height)
    named_column = first_length(style, "column-gap")
    if named_column is None and basis_width:
        raw_col = style.get("column-gap", "").strip()
        if raw_col.endswith("%"):
            named_column = length(raw_col, basis_width)
    if named_row is not None:
        row_gap = named_row
    if named_column is not None:
        column_gap = named_column
    return column_gap if direction == "row" else row_gap


def grid_column_count(style: Style, available: float | None = None) -> int:
    value = style.get("grid-template-columns", "").strip()
    if not value:
        return 0
    auto = auto_track_count(style, available)
    if auto:
        return auto
    match = GRID_REPEAT.search(value)
    if match:
        return int(match.group(1))
    return len([part for part in value.split() if part])


def expand_repeat(value: str) -> str:
    while True:
        match = re.search(r"repeat\(\s*([0-9]+)\s*,", value, re.IGNORECASE)
        if not match:
            return value
        start = match.start()
        depth = 0
        end = -1
        open_index = value.find("(", match.start())
        for index in range(open_index, len(value)):
            if value[index] == "(":
                depth += 1
            elif value[index] == ")":
                depth -= 1
                if depth == 0:
                    end = index
                    break
        if end < 0:
            return value
        inner = value[match.end():end].strip()
        count = int(match.group(1))
        value = value[:start] + " ".join([inner] * count) + value[end + 1:]


def split_tracks(value: str) -> list[str]:
    value = expand_repeat(value).strip()
    if not value:
        return []
    parts: list[str] = []
    depth = 0
    current = ""
    for char in value:
        if char == "(":
            depth += 1
        elif char == ")":
            depth = max(0, depth - 1)
        if char.isspace() and depth == 0:
            if current:
                parts.append(current)
                current = ""
        else:
            current += char
    if current:
        parts.append(current)
    return parts


def grid_flow(style: Style) -> str:
    """Return the auto-placement axis, folding ``dense`` into its axis."""
    value = style.get("grid-auto-flow", "").strip().lower()
    return "column" if "column" in value.split() else "row"


def explicit_grid_placement(style: Style, axis: str) -> str:
    """Return a non-auto ``grid-row``/``grid-column`` value, if any."""
    value = style.get(f"grid-{axis}", "").strip()
    return "" if value.lower() in {"", "auto"} else value


GRID_LINE_RE = re.compile(r"^-?[0-9]+$")
GRID_SPAN_RE = re.compile(r"^span\s+([0-9]+)$", re.IGNORECASE)
GRID_CONTAINER_ALIGN = {"flex-start": 1, "start": 1, "left": 1, "center": 2,
                        "flex-end": 3, "end": 3, "right": 3,
                        "space-between": 4, "space-around": 5, "space-evenly": 6}
GRID_ITEM_ALIGN = {"flex-start": 1, "start": 1, "center": 2,
                   "flex-end": 3, "end": 3, "stretch": 4}


def grid_integer_placement(value: str, track_count: int,
                           axis: str) -> tuple[int | None, int, bool, str | None]:
    """Parse an integer-line ``grid-row``/``grid-column`` placement.

    Returns ``(start, span, full, issue)`` where ``start`` is zero based or
    ``None`` for auto placement.  The converter's flattened row/cell model can
    express integer line starts and span counts, including ``1 / -1``; named
    lines, negative starts and placements that would create implicit tracks
    cannot be represented and are returned with an ``issue`` reason.
    """
    text = value.strip()
    if not text or text.lower() == "auto":
        return None, 1, False, None
    parts = [part.strip() for part in text.split("/")]
    if len(parts) > 2 or any(not part for part in parts):
        return None, 1, False, "only integer grid lines and span are supported"

    def side(part: str) -> tuple[str, int] | None:
        span_match = GRID_SPAN_RE.fullmatch(part)
        if span_match:
            return "span", int(span_match.group(1))
        if GRID_LINE_RE.fullmatch(part):
            return "line", int(part)
        if part.lower() == "auto":
            return "auto", 0
        return None

    first = side(parts[0])
    second = side(parts[1]) if len(parts) == 2 else None
    if first is None or (len(parts) == 2 and second is None):
        return None, 1, False, "named grid lines are not supported"

    start: int | None = None
    span = 1
    if len(parts) == 1:
        kind, number = first
        if kind == "span":
            span = number
        elif kind == "line" and number >= 1:
            start = number - 1
        elif kind == "line" and number == 0:
            return None, 1, False, "grid lines are one based"
        elif kind == "line":
            return None, 1, False, "negative grid lines are not supported"
        else:
            return None, 1, False, "only integer grid lines and span are supported"
    else:
        end_kind, end_number = second
        if end_kind == "span":
            span = end_number
            if first[0] == "line" and first[1] >= 1:
                start = first[1] - 1
            elif first[0] != "auto":
                return None, 1, False, "negative grid lines are not supported"
        elif end_kind == "line" and end_number == -1:
            if track_count <= 0 or first[0] != "line" or first[1] < 1:
                return None, 1, False, "negative grid lines are not supported"
            start = first[1] - 1
            span = track_count - start
        elif end_kind == "line" and end_number >= 1:
            if first[0] == "line" and first[1] >= 1:
                start = first[1] - 1
                span = end_number - first[1]
            elif first[0] == "auto":
                start = end_number - 2
                span = 1
            elif first[0] == "line" and first[1] == 0:
                return None, 1, False, "grid lines are one based"
            else:
                return None, 1, False, "negative grid lines are not supported"
        elif end_kind == "auto" and first[0] == "line" and first[1] >= 1:
            start = first[1] - 1
        elif first[0] == "span":
            return None, 1, False, "only integer grid lines and span are supported"
        else:
            return None, 1, False, "only integer grid lines and span are supported"
        if span < 1:
            return None, 1, False, "grid line order is reversed"

    if span < 1:
        return None, 1, False, "span must be a positive integer"
    if track_count <= 0:
        if start is not None:
            return None, 1, False, f"implicit grid {axis}s are not supported"
        if span > 1:
            return None, 1, False, f"implicit grid {axis}s are not supported"
        return None, 1, False, None
    if start is None:
        if span > track_count:
            return None, 1, False, f"grid {axis} span needs implicit tracks"
    elif start + span > track_count:
        return None, 1, False, f"grid {axis} placement needs implicit tracks"
    full = start == 0 and span == track_count
    return start, span, full, None


def grid_tracks(style: Style) -> tuple[list[str], list[str]]:
    shorthand = style.get("grid-template", "").strip()

    if shorthand and "/" in shorthand:
        rows, columns = shorthand.split("/", 1)
        return split_tracks(columns), split_tracks(rows)
    cols = split_tracks(style.get("grid-template-columns", ""))
    rows = split_tracks(style.get("grid-template-rows", ""))
    return cols, rows


def grid_span(style: Style, axis: str, count: int) -> tuple[int, int]:
    value = style.get(f"grid-{axis}", "").strip()
    if not value:
        return 0, 1
    first = value.split("/")[0].strip()
    try:
        return max(0, int(first) - 1), 1
    except ValueError:
        pass
    if first == "-1":
        return 0, count
    return 0, 1


def is_auto_track(track: str | None) -> bool:
    if not track:
        return False
    value = track.strip()
    if value == "auto":
        return True
    if value.startswith("minmax(") and value.endswith(")"):
        parts = value[7:-1].split(",", 1)
        return len(parts) == 2 and parts[1].strip() == "auto"
    return False


def intrinsic_width(element: Element, style: Style) -> float | None:
    explicit = first_length(style, "width")
    if explicit is not None:
        return explicit
    text = "".join(child for child in element.children
                   if isinstance(child, str) and child.strip())
    text = text.strip()
    if not text or ImageFont is None:
        return None
    size = font_size(style, 13.0)
    font_path = ROOT / "assets/fonts/InterVariable.ttf"
    try:
        font = ImageFont.truetype(str(font_path), max(1, int(round(size))))
        width = float(font.getlength(text))
    except Exception:
        return None
    top, right, bottom, left = padding_edges(style)
    width += left + right + border_side(style, "left") + border_side(style, "right")
    return width


def text_width(text: str, size: float) -> float | None:
    if not text or ImageFont is None:
        return None
    try:
        font = ImageFont.truetype(str(ROOT / "assets/fonts/InterVariable.ttf"), max(1, int(round(size))))
        return float(font.getlength(text))
    except Exception:
        return None


def track_size(track: str, basis: float | None = None) -> tuple[float | None, bool]:
    track = track.strip()
    if track.startswith("minmax(") and track.endswith(")"):
        parts = [part.strip() for part in track[7:-1].split(",", 1)]
        if len(parts) == 2:
            low, high = parts
            if high == "auto" or low == "auto":
                return None, False
            return track_size(high)
    if track.startswith("min(") and track.endswith(")"):
        parts = [part.strip() for part in track[4:-1].split(",")]
        for part in reversed(parts):
            if part.endswith("px"):
                try:
                    return float(part[:-2]), False
                except ValueError:
                    break
        return None, False
    if track.endswith("px"):
        try:
            return float(track[:-2]), False
        except ValueError:
            return None, False
    if track.endswith("%"):
        try:
            percent = float(track[:-1])
            return ((basis * percent / 100.0) if basis is not None else percent), False
        except ValueError:
            return None, False
    if is_auto_track(track):
        return None, False
    if track.endswith("fr") or track.startswith("minmax"):
        return None, True
    return None, False


ROTATE_FUNCTION = re.compile(r"rotate\(\s*([^)]*)\)", re.IGNORECASE)


def transform_source(style: Style) -> str:
    """The transform list in CSS order: translate, rotate, scale, then transform."""
    parts = []
    translate = style.get("translate", "").strip()
    if translate and translate != "none":
        parts.append(f"translate({translate})")
    rotate = style.get("rotate", "").strip()
    if rotate and rotate != "none":
        parts.append(f"rotate({rotate})")
    scale = style.get("scale", "").strip()
    if scale and scale != "none":
        parts.append(f"scale({scale})")
    transform = style.get("transform", "").strip()
    if transform and transform != "none":
        parts.append(transform)
    return " ".join(parts)


def transform_origin_axes(style: Style):
    text = style.get("transform-origin", "").strip()
    if not text:
        return None
    parts = text.split()
    def parse(token: str):
        token = token.lower()
        if token.endswith("px"):
            try:
                return (float(token[:-2]), True)
            except ValueError:
                return None
        if token == "left" or token == "top":
            return (0.0, False)
        if token == "center":
            return (0.5, False)
        if token == "right" or token == "bottom":
            return (1.0, False)
        if token.endswith("%"):
            try:
                return (float(token[:-1]) / 100.0, False)
            except ValueError:
                return None
        return None
    first = parse(parts[0]) if parts else None
    second = parse(parts[1]) if len(parts) > 1 else (0.5, False)
    if first is None or second is None:
        return None
    if len(parts) == 1 and parts[0].lower() in ("top", "bottom"):
        return ((0.5, False), first)
    if parts and parts[0].lower() in ("top", "bottom"):
        return (second, first)
    return (first, second)

def transform_origin(style: Style) -> tuple[float, float] | None:
    axes = transform_origin_axes(style)
    if axes is None or axes[0][1] or axes[1][1]:
        return None
    return (axes[0][0], axes[1][0])

def transform_origin_px(style: Style) -> tuple[float, float] | None:
    axes = transform_origin_axes(style)
    if axes is None or not axes[0][1] or not axes[1][1]:
        return None
    return (axes[0][0], axes[1][0])

def transform_rotate(style: Style) -> float | None:
    source = transform_source(style)
    if len(ROTATE_FUNCTION.findall(source)) > 1:
        return None
    match = ROTATE_FUNCTION.search(source)
    if not match:
        return 0.0
    value = match.group(1).strip()
    try:
        if value.endswith("deg"):
            degrees = float(value[:-3])
        elif value.endswith("grad"):
            return float(value[:-4]) * 3.141592653589793 / 200.0
        elif value.endswith("rad"):
            return float(value[:-3])
        elif value.endswith("turn"):
            return float(value[:-4]) * 6.283185307179586
        else:
            degrees = float(value)
    except ValueError:
        return None
    return degrees * 3.141592653589793 / 180.0


SCALE_FUNCTION = re.compile(r"scale\(\s*([^)]*)\)", re.IGNORECASE)


def transform_scale(style: Style) -> float | None:
    source = transform_source(style)
    if len(SCALE_FUNCTION.findall(source)) > 1:
        return None
    match = SCALE_FUNCTION.search(source)
    if not match:
        return 1.0
    values = [part for part in re.split(r"[,\s]+", match.group(1).strip()) if part]
    if not values:
        return None
    try:
        numbers = [float(value) for value in values[:2]]
    except ValueError:
        return None
    if len(numbers) > 1 and abs(numbers[0] - numbers[1]) > 1e-9:
        return None
    scale = numbers[0]
    return scale if scale > 0.0 else None


def transform_translates_after_turn(style: Style) -> bool:
    """True when a translate is listed after a rotate or scale.

    CSS applies that translate before the turn. The engine applies its translate
    first and then turns the box about its centre, so such a transform is reported.
    """
    source = transform_source(style).lower()
    turn = re.search(r"rotate\(|scale\(", source)
    return turn is not None and re.search(r"translate(?:x|y|3d)?\(", source[turn.end():]) is not None


NATIVE_TRANSFORM_FUNCTIONS = frozenset({"translate", "translatex", "translatey", "translate3d", "rotate", "scale"})
TRANSFORM_FUNCTION_TOKEN = re.compile(r"[a-z][a-z0-9]*\(|[()]", re.IGNORECASE)


def transform_top_level_functions(source: str) -> list[str]:
    """The functions a transform list applies, not those nested inside their arguments."""
    names = []
    depth = 0
    for match in TRANSFORM_FUNCTION_TOKEN.finditer(source):
        token = match.group(0)
        if token == ")":
            depth = max(0, depth - 1)
        elif token == "(":
            depth += 1
        else:
            if depth == 0:
                names.append(token[:-1])
            depth += 1
    return names


def transform_foreign_function(style: Style) -> str | None:
    """The first top-level transform function the engine has no native state for, or None."""
    for name in transform_top_level_functions(transform_source(style)):
        if name.lower() not in NATIVE_TRANSFORM_FUNCTIONS:
            return name
    return None


def translate_offsets(style: Style, width: float | None = None,
                      height: float | None = None) -> tuple[float, float] | None:
    source = transform_source(style)
    if not source:
        return (0.0, 0.0)
    x = 0.0
    y = 0.0
    found = False
    for axis, body in TRANSLATE_FUNCTION.findall(source):
        parts = split_function_args(body)
        values: list[float] = []
        for index, part in enumerate(parts[:2]):
            basis = width if index == 0 else height
            parsed = parse_length(part, basis)
            if parsed is None and part.endswith("%") and basis is not None:
                try:
                    parsed = basis * float(part[:-1]) / 100.0
                except ValueError:
                    parsed = None
            if parsed is None:
                return None
            values.append(parsed)
        if not values:
            return None
        axis = axis.upper()
        if axis == "X":
            x += values[0]
        elif axis == "Y":
            y += values[0]
        else:
            x += values[0]
            if len(values) > 1:
                y += values[1]
        found = True
    return (x, y) if found else (0.0, 0.0)


def transform_translate_x(style: Style) -> float | None:
    source = transform_source(style)
    if not TRANSLATE_FUNCTION.search(source):
        return None
    offsets = translate_offsets(style)
    return offsets[0] if offsets is not None else None

def transform_translate_y(style: Style) -> float | None:
    source = transform_source(style)
    if not TRANSLATE_FUNCTION.search(source):
        return None
    offsets = translate_offsets(style)
    return offsets[1] if offsets is not None else None

# -- Transform lists as one matrix ---------------------------------------------
# A CSS transform list multiplies 4 x 4 matrices, the rightmost function applied first:
# `rotate(45deg) translate(10px, 0)` moves the box, then turns it. A box lies in the plane
# z = 0, so only rows and columns 1, 2 and 4 reach the screen. Dividing them by the last
# entry gives the engine's matrix: x' = (a x + c y + e) / w, y' = (b x + d y + f) / w,
# with w = p x + q y + 1. A list that is a similarity (rotation and uniform scale with a
# translation) keeps the similarity props, which the engine has always used.

Matrix4 = list[list[float]]
TRANSFORM_CALL = re.compile(r"[a-zA-Z][a-zA-Z0-9]*\(")
ANGLE_UNITS = (("grad", math.pi / 200.0), ("deg", math.pi / 180.0), ("turn", 2.0 * math.pi), ("rad", 1.0))
AXIS_KEYWORDS = {"x": (1.0, 0.0, 0.0), "y": (0.0, 1.0, 0.0), "z": (0.0, 0.0, 1.0)}


def identity4() -> Matrix4:
    return [[1.0 if row == column else 0.0 for column in range(4)] for row in range(4)]


def multiply4(left: Matrix4, right: Matrix4) -> Matrix4:
    return [[sum(left[row][k] * right[k][column] for k in range(4)) for column in range(4)]
            for row in range(4)]


def translation4(x: float, y: float, z: float = 0.0) -> Matrix4:
    matrix = identity4()
    matrix[0][3], matrix[1][3], matrix[2][3] = x, y, z
    return matrix


def scaling4(x: float, y: float, z: float = 1.0) -> Matrix4:
    matrix = identity4()
    matrix[0][0], matrix[1][1], matrix[2][2] = x, y, z
    return matrix


def turning4(axis: tuple[float, float, float], angle: float) -> Matrix4:
    """A turn about an axis (Rodrigues' formula). A zero axis turns nothing."""
    length = math.sqrt(sum(part * part for part in axis))
    if length == 0.0:
        return identity4()
    x, y, z = (part / length for part in axis)
    sine, cosine = math.sin(angle), math.cos(angle)
    cross = [[0.0, -z, y], [z, 0.0, -x], [-y, x, 0.0]]
    cross_squared = [[sum(cross[row][i] * cross[i][column] for i in range(3)) for column in range(3)]
                     for row in range(3)]
    matrix = identity4()
    for row in range(3):
        for column in range(3):
            matrix[row][column] = ((1.0 if row == column else 0.0) + sine * cross[row][column]
                                   + (1.0 - cosine) * cross_squared[row][column])
    return matrix


def parse_transform_angle(text: str) -> float | None:
    token = text.strip().lower()
    for unit, scale in ANGLE_UNITS:
        if token.endswith(unit):
            try:
                return float(token[:-len(unit)]) * scale
            except ValueError:
                return None
    try:
        return float(token) * math.pi / 180.0  # a bare number reads as degrees, as rotate() always has
    except ValueError:
        return None


def parse_transform_number(text: str, percent: bool = True) -> float | None:
    token = text.strip()
    try:
        if percent and token.endswith("%"):
            return float(token[:-1]) / 100.0
        return float(token)
    except ValueError:
        return None


def transform_calls(source: str) -> list[tuple[str, str]] | None:
    """The (name, arguments) pairs of a transform list, or None when the text is not one."""
    calls: list[tuple[str, str]] = []
    index = 0
    while index < len(source):
        if source[index].isspace():
            index += 1
            continue
        match = TRANSFORM_CALL.match(source, index)
        if match is None:
            return None
        depth = 1
        end = match.end()
        while end < len(source) and depth:
            if source[end] == "(":
                depth += 1
            elif source[end] == ")":
                depth -= 1
            end += 1
        if depth:
            return None
        calls.append((source[index:match.end() - 1].lower(), source[match.end():end - 1]))
        index = end
    return calls


def transform_step(name: str, body: str, width: float | None, height: float | None) -> tuple[Matrix4 | None, str]:
    """The matrix of one transform function, or None and the reason there is none."""
    args = split_function_args(body)
    count = len(args)
    refuse = f"{name}() has no native matrix form"
    bad_length = "a translate needs a length, or a percentage of a known box"
    if name in ("translatex", "translatey", "translatez"):
        if count != 1:
            return None, refuse
        basis = {"translatex": width, "translatey": height, "translatez": None}[name]
        value = _edge_length(args[0], basis)
        if value is None:
            return None, bad_length
        if name == "translatex":
            return translation4(value, 0.0), ""
        if name == "translatey":
            return translation4(0.0, value), ""
        return translation4(0.0, 0.0, value), ""
    if name in ("translate", "translate3d"):
        if count not in (1, 2, 3) or (name == "translate3d" and count != 3):
            return None, refuse
        x = _edge_length(args[0], width)
        y = _edge_length(args[1], height) if count > 1 else 0.0
        z = _edge_length(args[2], None) if count > 2 else 0.0
        if x is None or y is None or z is None:
            return None, bad_length
        return translation4(x, y, z), ""
    if name in ("scale", "scale3d", "scalex", "scaley", "scalez"):
        values = [parse_transform_number(arg) for arg in args]
        if not values or None in values:
            return None, refuse
        if name == "scale" and count == 1:
            return scaling4(values[0], values[0]), ""
        if name == "scale" and count == 2:
            return scaling4(values[0], values[1]), ""
        if name in ("scale", "scale3d") and count == 3:
            return scaling4(values[0], values[1], values[2]), ""
        if name == "scalex" and count == 1:
            return scaling4(values[0], 1.0), ""
        if name == "scaley" and count == 1:
            return scaling4(1.0, values[0]), ""
        if name == "scalez" and count == 1:
            return scaling4(1.0, 1.0, values[0]), ""
        return None, refuse
    if name in ("rotatex", "rotatey", "rotatez"):
        angle = parse_transform_angle(args[0]) if count == 1 else None
        if angle is None:
            return None, refuse
        axis = {"rotatex": (1.0, 0.0, 0.0), "rotatey": (0.0, 1.0, 0.0), "rotatez": (0.0, 0.0, 1.0)}[name]
        return turning4(axis, angle), ""
    if name in ("rotate", "rotate3d"):
        # rotate(angle), rotate(x angle), rotate(x y z angle) and rotate3d(x, y, z, angle).
        if count == 1 and name == "rotate":
            axis, angle_text = (0.0, 0.0, 1.0), args[0]
        elif count == 2 and name == "rotate" and args[0].lower() in AXIS_KEYWORDS:
            axis, angle_text = AXIS_KEYWORDS[args[0].lower()], args[1]
        elif count == 4:
            numbers = [parse_transform_number(arg, percent=False) for arg in args[:3]]
            if None in numbers:
                return None, refuse
            axis, angle_text = (numbers[0], numbers[1], numbers[2]), args[3]
        else:
            return None, refuse
        angle = parse_transform_angle(angle_text)
        if angle is None:
            return None, refuse
        return turning4(axis, angle), ""
    if name in ("skew", "skewx", "skewy"):
        angles = [parse_transform_angle(arg) for arg in args]
        if not angles or None in angles:
            return None, refuse
        if name == "skew" and count in (1, 2):
            across, down = angles[0], (angles[1] if count == 2 else 0.0)
        elif name == "skewx" and count == 1:
            across, down = angles[0], 0.0
        elif name == "skewy" and count == 1:
            across, down = 0.0, angles[0]
        else:
            return None, refuse
        if abs(math.cos(across)) < 1e-9 or abs(math.cos(down)) < 1e-9:
            return None, "a skew of 90 degrees has no matrix form"
        matrix = identity4()
        matrix[0][1] = math.tan(across)
        matrix[1][0] = math.tan(down)
        return matrix, ""
    if name == "matrix" and count == 6:
        values = [parse_transform_number(arg, percent=False) for arg in args]
        if None in values:
            return None, refuse
        a, b, c, d, e, f = values
        matrix = identity4()
        matrix[0][0], matrix[1][0], matrix[0][1], matrix[1][1] = a, b, c, d
        matrix[0][3], matrix[1][3] = e, f
        return matrix, ""
    if name == "matrix3d" and count == 16:
        values = [parse_transform_number(arg, percent=False) for arg in args]
        if None in values:
            return None, refuse
        matrix = identity4()
        for row in range(4):
            for column in range(4):
                matrix[row][column] = values[column * 4 + row]  # CSS lists the columns in turn
        return matrix, ""
    if name == "perspective" and count == 1:
        if args[0].strip().lower() == "none":
            return identity4(), ""
        depth = _edge_length(args[0], None)
        if depth is None or depth <= 0.0:
            return None, "perspective() needs a length above zero"
        matrix = identity4()
        matrix[3][2] = -1.0 / depth
        return matrix, ""
    return None, refuse


def transform_product(source: str, width: float | None, height: float | None) -> tuple[Matrix4 | None, str]:
    calls = transform_calls(source)
    if calls is None:
        return None, "the transform list does not parse"
    product = identity4()
    for name, body in calls:
        step, reason = transform_step(name, body, width, height)
        if step is None:
            return None, reason
        product = multiply4(product, step)
    return product, ""


@dataclass
class TransformPlan:
    """How a base element's transform reaches the engine: nothing, the similarity props
    (translate, rotate and uniform scale), one matrix, or a reason it is left out."""

    kind: str
    source: str = ""
    offsets: tuple[float, float] = (0.0, 0.0)
    scale: float = 1.0
    rotation: float = 0.0
    matrix: tuple[float, ...] = ()
    reason: str = ""
    notes: list[str] = field(default_factory=list)
    faces_away: bool = False  # the box is seen from its back: backface-visibility hides it


def transform_origin_point(style: Style, width: float | None, height: float | None) -> tuple[float, float] | None:
    axes = transform_origin_axes(style) or ((0.5, False), (0.5, False))
    (x, x_px), (y, y_px) = axes
    ox = x if x_px else (x * width if width is not None else None)
    oy = y if y_px else (y * height if height is not None else None)
    if ox is None or oy is None:
        return None
    return ox, oy


def matrix_notes(style: Style, matrix: tuple[float, ...], width: float | None, height: float | None) -> list[str]:
    notes: list[str] = []
    parts = style.get("transform-origin", "").split()
    if len(parts) == 3 and parse_length(parts[2]) != 0.0:
        notes.append("transform-origin z is ignored; the engine turns the box about its x and y origin")
    p, q = matrix[6], matrix[7]
    origin = transform_origin_point(style, width, height)
    if (p or q) and width is not None and height is not None and origin is not None:
        for cx, cy in ((0.0, 0.0), (width, 0.0), (0.0, height), (width, height)):
            if p * (cx - origin[0]) + q * (cy - origin[1]) + 1.0 <= 0.0:
                notes.append("part of the box lies behind the perspective; CSS clips that part and the engine draws it")
                break
    return notes


def transform_plan(style: Style, width: float | None = None, height: float | None = None) -> TransformPlan:
    source = transform_source(style)
    if not source:
        return TransformPlan("none")
    product, reason = transform_product(source, width, height)
    if product is None:
        return TransformPlan("unsupported", source, reason=reason)
    # Restrict to the plane: rows and columns 1, 2 and 4 (indices 0, 1 and 3).
    picked = [[product[row][column] for column in (0, 1, 3)] for row in (0, 1, 3)]
    last = picked[2][2]
    if abs(last) < 1e-9:
        return TransformPlan("unsupported", source, reason="the transform flattens the box to a line or a point")
    (a, c, e), (b, d, f), (p, q, _) = [[value / last for value in row] for row in picked]
    determinant = a * (d - f * q) - c * (b - f * p) + e * (b * q - d * p)
    if abs(determinant) < 1e-9:
        return TransformPlan("unsupported", source, reason="the transform flattens the box to a line or a point")
    if abs(p) < 1e-9 and abs(q) < 1e-9 and abs(a - d) < 1e-9 and abs(b + c) < 1e-9:
        rotation = math.atan2(b, a)
        if abs(rotation) < 1e-9:
            rotation = 0.0
        return TransformPlan("similarity", source, (e, f), math.hypot(a, b), rotation,
                             faces_away=a * d - c * b < -1e-9)
    matrix = (a, b, c, d, e, f, p, q)
    return TransformPlan("matrix", source, matrix=matrix, notes=matrix_notes(style, matrix, width, height),
                         faces_away=a * d - c * b < -1e-9)


def backface_turned_away(style: Style) -> bool:
    """True when backface-visibility: hidden hides the box at rest, because its back faces the viewer.

    The sign of the 2 x 2 linear part tells which side faces the viewer; perspective and
    animation are not taken into account."""
    if style.get("backface-visibility", "").strip().lower() != "hidden":
        return False
    return transform_plan(style).faces_away


def matrix_literal(matrix: tuple[float, ...]) -> str:
    return "Matrix2D(" + ", ".join(f"{round(value, 6) + 0.0:.6f}" for value in matrix) + ")"


def absolute_shift_args(shift: tuple[float, float], left_placed: bool, top_placed: bool) -> list[str]:
    """Translate props for the axes of an absolutely positioned box that left or top did not carry."""
    args: list[str] = []
    if shift[0] and not left_placed:
        args.append(f"offsetX = {shift[0]:.1f}")
    if shift[1] and not top_placed:
        args.append(f"offsetY = {shift[1]:.1f}")
    return args


def box_edges(style: Style, name: str) -> tuple[float, float, float, float]:
    """Top, right, bottom and left lengths of a margin, padding, border or inset value."""
    return box_side_edges(style, name, None)


def _edge_length(part: str, basis: float | None) -> float | None:
    parsed = parse_length(part, basis)
    if parsed is None and basis and part.endswith("%"):
        try:
            parsed = basis * float(part[:-1]) / 100.0
        except ValueError:
            parsed = None
    return parsed


def padding_edges(style: Style, basis: float | None = None) -> tuple[float, float, float, float]:
    return box_side_edges(style, "padding", basis)
    return (lengths[0],) * 4



# The engine's custom font slots and family numbers (engine/include/kui/kui.h).
KUI_FONT_SLOT_FIRST = 17
KUI_FONT_SLOT_COUNT = 23
KUI_FONT_FAMILY_CUSTOM = 100
FONT_FILE_SUFFIXES = (".ttf", ".otf", ".ttc", ".otc", ".woff", ".woff2")


@dataclass(frozen=True)
class FontFace:
    """One @font-face rule: its family, the weights and style it declares, and the files it lists."""
    family: str
    low: int
    high: int
    italic: bool
    urls: tuple[str, ...]
    line: int
    unicode_range: bool


@dataclass(frozen=True)
class CustomFace:
    """A face loaded into an engine slot, as font matching sees it."""
    low: int
    high: int
    italic: bool
    slot: int


def font_face_rule(declarations: dict[str, str], line: int) -> FontFace | None:
    """The FontFace an @font-face rule declares, or None when it names no family or lists no url()."""
    family = declarations.get("font-family", "").strip().strip("\"'").strip().lower()
    urls = tuple(match.group(1).strip()
                 for match in re.finditer(r"url\(\s*[\"']?([^\"')]+?)[\"']?\s*\)", declarations.get("src", "")))
    if not family or not urls:
        return None
    low, high = font_weight_range(declarations.get("font-weight", "normal"))
    style = declarations.get("font-style", "normal").strip().lower()
    return FontFace(family, low, high, style.startswith(("italic", "oblique")), urls, line,
                    "unicode-range" in declarations)


def font_weight_range(value: str) -> tuple[int, int]:
    """The weights a font-weight descriptor declares: one weight, or the range a variable font covers."""
    words = value.strip().lower().split()
    if words == ["bold"]:
        return (700, 700)
    numbers = [min(1000, max(1, int(float(word)))) for word in words if re.fullmatch(r"\d+(\.\d+)?", word)]
    if not numbers:
        return (400, 400)
    return (numbers[0], max(numbers[0], numbers[-1]))


def weight_rank(desired: int, low: int, high: int) -> tuple[int, int]:
    """Where a face covering the weights low to high ranks for a desired weight, in the order CSS font
    matching tries them (CSS Fonts 4, font-weight matching). Lower ranks win; the second number orders
    faces within one rank."""
    if low <= desired <= high:
        return (0, 0)
    if desired < 400:
        return (1, desired - high) if high < desired else (2, low - desired)
    if desired > 500:
        return (1, low - desired) if low > desired else (2, desired - high)
    if desired < low <= 500:
        return (1, low - desired)
    if high < desired:
        return (2, desired - high)
    return (3, low - 500)


def match_custom_face(faces: list[CustomFace], weight: int, italic: bool) -> int:
    """The slot font matching picks from one family: the style first, then the nearest weight. Of two
    faces that tie, the one declared later wins, as in CSS."""
    styled = [face for face in faces if face.italic == italic] or faces
    best = min(range(len(styled)),
               key=lambda index: (weight_rank(weight, styled[index].low, styled[index].high), -index))
    return styled[best].slot


def font_family_index(family: str) -> int:
    """The face index for a font-family list: the first name a bundled face covers, else the default."""
    for raw in family.split(","):
        index = _font_family_name_index(raw.strip().strip("\"'").lower())
        if index is not None:
            return index
    return 0


def _font_family_name_index(name: str) -> int | None:
    """The face index for one family name, or None when no bundled face covers it."""
    # Index 4 is the platform UI face. Chromium resolves system-ui to it, not to
    # Arial, and its line box height differs from Arial's.
    if name == "system-ui":
        return 4
    if name == "inter":
        return 0
    if "mono" in name or name in {"menlo", "consolas"} or "jetbrains" in name:
        return 1
    if name == "serif" or "georgia" in name or "times" in name:
        return 2
    if name in {"sans-serif", "ui-sans-serif", "-apple-system"} or "arial" in name or "helvetica" in name:
        return 3
    return None


BOX_SIDES = ("top", "right", "bottom", "left")


def box_longhands(prefix: str, value: str) -> list[tuple[str, str]]:
    """The four longhands of a margin or padding shorthand, in side order.

    A shorthand takes one to four values, as in CSS. Any other count gives no longhands."""
    parts = _split_ws_top_level(value)
    if len(parts) == 1:
        four = parts * 4
    elif len(parts) == 2:
        four = [parts[0], parts[1], parts[0], parts[1]]
    elif len(parts) == 3:
        four = [parts[0], parts[1], parts[2], parts[1]]
    elif len(parts) == 4:
        four = parts
    else:
        return []
    return [(f"{prefix}-{side}", part) for side, part in zip(BOX_SIDES, four)]


def box_side_length(style: Style, name: str, basis: float | None) -> float | None:
    """A longhand's length. A percentage resolves against `basis` when one is given."""
    parsed = first_length(style, name)
    if parsed is None and basis:
        raw = style.get(name, "").strip()
        if raw.endswith("%"):
            try:
                parsed = basis * float(raw[:-1]) / 100.0
            except ValueError:
                parsed = None
    return parsed


def box_side_edges(style: Style, prefix: str, basis: float | None) -> tuple[float, float, float, float]:
    """Top, right, bottom and left lengths of a box property, in CSS side order.

    The shorthand sets every side it names. For margin and padding, a longhand such as
    `margin-bottom` then sets its own side, because `box_longhands` writes a shorthand's longhands
    over earlier ones when the shorthand is applied. The result matches the cascade whatever the
    order of the rules."""
    value = style.get(prefix, "")
    parts = [value.strip()] if value.strip().lower().startswith(("calc(", "min(", "max(", "clamp(")) else value.split()
    lengths = [_edge_length(part, basis) for part in parts]
    edges: list[float | None]
    if not parts or any(length is None for length in lengths):
        edges = [box_side_length(style, f"{prefix}-{side}", basis) for side in BOX_SIDES]
    elif len(parts) == 1:
        edges = [lengths[0]] * 4
    elif len(parts) == 2:
        edges = [lengths[0], lengths[1], lengths[0], lengths[1]]
    elif len(parts) == 3:
        edges = [lengths[0], lengths[1], lengths[2], lengths[1]]
    else:
        edges = list(lengths[:4])
    if prefix in ("margin", "padding"):
        for index, side in enumerate(BOX_SIDES):
            longhand = box_side_length(style, f"{prefix}-{side}", basis)
            if longhand is not None:
                edges[index] = longhand
    top, right, bottom, left = (edge or 0.0 for edge in edges)
    return top, right, bottom, left


def margin_edges(style: Style, basis: float | None = None) -> tuple[float, float, float, float]:
    return box_side_edges(style, "margin", basis)


def grid_child_width(style: Style, available: float) -> float:
    _, right, _, left = margin_edges(style, available)
    return max(0.0, available - left - right -
               border_side(style, "left") - border_side(style, "right"))


STRETCH_ALIGNMENT = {"", "auto", "normal", "stretch"}


def grid_stretch_sizes(child_style: Style, container_style: Style,
                       width: float | None, height: float | None) -> tuple[float | None, float | None]:
    """Return the grid-area size that a grid item stretches to on each axis.

    An item with an auto size and a normal or stretch alignment fills its grid
    area, so an empty item with a background keeps that size. Items that align
    to a side or set their own size return None for that axis.
    """
    justify = (child_style.get("justify-self", "").strip()
               or container_style.get("justify-items", "").strip())
    align = (child_style.get("align-self", "").strip()
             or container_style.get("align-items", "").strip())
    stretch_width = width if (child_style.get("width", "").strip() in {"", "auto"}
                              and justify in STRETCH_ALIGNMENT) else None
    stretch_height = height if (child_style.get("height", "").strip() in {"", "auto"}
                                and align in STRETCH_ALIGNMENT) else None
    return stretch_width, stretch_height

def padding(style: Style) -> float | None:
    value = style.get("padding")
    if not value:
        return first_length(style, "padding-top")
    parts = value.split()
    if len(parts) == 1:
        return parse_length(parts[0])
    if len(parts) == 2:
        return parse_length(parts[1])
    if len(parts) == 4:
        return parse_length(parts[3])
    return parse_length(parts[0])


def add_opacity_arg(args: list[str], style: Style) -> None:
    if style.get("visibility", "").strip().lower() in {"hidden", "collapse"} or backface_turned_away(style):
        args.append("opacity = 0.00")
        return
    opacity = style.get("opacity", "").strip()
    if not opacity:
        return
    try:
        value = float(opacity[:-1]) / 100.0 if opacity.endswith("%") else float(opacity)
    except ValueError:
        return
    if 0.0 <= value < 1.0:
        args.append(f"opacity = {value:.2f}")


def state_border_color(style: Style) -> tuple[int | None, str | None]:
    """Return a uniform border colour and the text that made it non-uniform."""
    shorthand = style.get("border-color", "").strip()
    if shorthand:
        values = _split_ws_top_level(shorthand)
    else:
        sides = [style.get(f"border-{side}-color", "").strip()
                 for side in ("top", "right", "bottom", "left")]
        if any(sides):
            if not all(sides):
                return None, " ".join(value or "currentColor" for value in sides)
            values = sides
        else:
            border_value = style.get("border", "").strip()
            for token in _split_ws_top_level(border_value):
                parsed = parse_color(token)
                if parsed is not None:
                    return parsed, None
            return None, None
    colors = [parse_color(value) for value in values]
    if not colors or any(color is None for color in colors):
        return None, None
    if any(color != colors[0] for color in colors):
        return None, " ".join(values)
    return colors[0], None


# CSS border sides in the order the shorthand lists them; the engine indexes sides left, top, right, bottom.
CSS_SIDE_ORDER = ("top", "right", "bottom", "left")


def state_side_colours(style: Style) -> tuple[list[int] | None, str | None]:
    """The four colours a state rule gives the border sides, in engine order: left, top, right, bottom.

    A zero entry leaves that side on its base colour. The first value is None when the rule names no
    side apart from one uniform colour, which state_border_color converts, or when every side agrees.
    The second value is a declared side colour the engine cannot paint.
    """
    named = [""] * 4
    shorthand = _split_ws_top_level(style.get("border-color", "").strip())
    if len(shorthand) == 1:
        named = shorthand * 4
    elif len(shorthand) == 2:
        named = [shorthand[0], shorthand[1], shorthand[0], shorthand[1]]
    elif len(shorthand) == 3:
        named = [shorthand[0], shorthand[1], shorthand[2], shorthand[1]]
    elif len(shorthand) == 4:
        named = list(shorthand)
    for index, side in enumerate(CSS_SIDE_ORDER):
        value = style.get(f"border-{side}-color", "").strip()
        if not value:
            value = next((token for token in _split_ws_top_level(style.get(f"border-{side}", ""))
                          if parse_color(token) is not None), "")
        if value:
            named[index] = value
    if not any(named):
        return None, None
    fill = next((token for token in _split_ws_top_level(style.get("border", ""))
                 if parse_color(token) is not None), "")
    colours: list[int] = []
    for value in named:
        value = value or fill
        if not value:
            colours.append(0)
            continue
        colour = parse_color(value)
        if colour is None or colour == 0:
            return None, value
        colours.append(colour)
    if all(colours) and len(set(colours)) == 1:
        return None, None
    top, right, bottom, left = colours
    return [left, top, right, bottom], None


def pseudo_match(selector: str, pseudo: str) -> re.Match[str] | None:
    """The first place a selector names this pseudo-class. ':focus' does not match ':focus-visible'."""
    return re.search(re.escape(pseudo) + r"(?![\w-])", selector)


def state_style(element: Element, rules: list[Rule], variables: dict[str, str],
                pseudo: str, unsupported: list[tuple[str, int, str, str, str]]) -> Style:
    style = Style()
    for rule in rules:
        found = pseudo_match(rule.selector, pseudo)
        if found is None or rule.media_max is not None:
            continue
        tail = rule.selector[found.end():]
        split = hover_scope_split(rule.selector, pseudo)
        line = rule.declarations[0][2] if rule.declarations else element.line
        if split is not None and pseudo in (":hover", ":active"):
            # A scoped state rule styles its target through the state of the element it names,
            # which state_visual_args and the text colour pass apply with that scope. A general
            # sibling selector with several matching earlier siblings has no single scope, so it
            # is reported.
            head, target, combinator = split
            earlier = [sibling for sibling in sibling_elements_before(element) if selector_matches(sibling, head)]
            if combinator == "~" and selector_matches(element, target) and len(earlier) > 1:
                entry = ("style.css", line, rule.selector,
                         f"several earlier siblings match a general sibling {pseudo} selector, so no scope applies",
                         "ignored")
                if entry not in unsupported:
                    unsupported.append(entry)
            continue
        if split is not None or re.search(r"[>+~]", tail):
            entry = ("style.css", line, rule.selector,
                     f"{pseudo} on an ancestor, or a child or sibling selector, is not converted", "ignored")
            if entry not in unsupported:
                unsupported.append(entry)
            continue
        bare = re.sub(re.escape(pseudo) + r"(?![\w-])", "", rule.selector)
        if not selector_matches(element, bare):
            continue
        for name, value, line in rule.declarations:
            clean, _ = split_important(value)
            resolved, ok = resolve_vars(clean, variables)
            if not ok:
                continue
            style.values[name] = resolved
            style.origins[name] = ("style.css", line)
    return style


def state_background(element: Element, rules: list[Rule], variables: dict[str, str],
                     pseudo: str, unsupported: list[tuple[str, int, str, str, str]]) -> int | None:
    style = state_style(element, rules, variables, pseudo, unsupported)
    if style.get("background") or style.get("background-color"):
        return background(style, unsupported, "style.css", element.line)
    return None


def focus_visual_args(element: Element, rules: list[Rule], variables: dict[str, str],
                      unsupported: list[tuple[str, int, str, str, str]]) -> list[str]:
    """Focus styles. ':focus' applies to every focus. ':focus-visible' is emitted under its own
    names, so the engine shows it for keyboard focus and on text fields only."""
    plain = state_style(element, rules, variables, ":focus", unsupported)
    visible = state_style(element, rules, variables, ":focus-visible", unsupported)
    return (focus_style_args(plain, element, unsupported, "focus")
            + focus_style_args(visible, element, unsupported, "focusVisible"))


def focus_style_args(style: Style, element: Element, unsupported: list[tuple[str, int, str, str, str]],
                     prefix: str) -> list[str]:
    if not style.values:
        return []
    args: list[str] = []
    if style.get("background") or style.get("background-color"):
        color = background(style, unsupported, "style.css", element.line)
        if color is not None:
            args.append(f"{prefix}FillColor = 0x{color:08X}")
    border_value = style.get("border-color")
    if not border_value and style.get("border"):
        parsed = parse_color(style.get("border", "").split()[-1])
        border_value = style.get("border") if parsed is not None else None
    if border_value:
        parsed = parse_color(border_value.split()[0])
        if parsed is not None:
            args.append(f"{prefix}BorderColor = 0x{parsed:08X}")
    radius_value = style.get("border-radius", "").strip()
    if radius_value and "%" not in radius_value:
        radius = parse_length(radius_value.split()[0])
        if radius is not None:
            args.append(f"{prefix}Radius = {radius:.1f}")
    return args


PSEUDO_BOX_PROPERTIES = {"width", "height", "background", "background-color",
                          "background-image", "border", "border-width", "border-color",
                          "border-radius", "position", "top", "right", "bottom", "left"}


def pseudo_declarations(element: Element, rules: list[Rule], variables: dict[str, str],
                        pseudo: str) -> dict[str, str]:
    declarations: dict[str, str] = {}
    for rule in rules:
        if rule.media_max is not None:
            continue
        for selector in rule.selector.split(","):
            selector = selector.strip()
            if not selector.endswith(pseudo):
                continue
            bare = selector[: -len(pseudo)].strip()
            if not bare or ":" in bare:
                continue
            if not selector_matches(element, bare):
                continue
            for name, value, _line in rule.declarations:
                clean, _ = split_important(value)
                resolved, ok = resolve_vars(clean, variables)
                if ok:
                    declarations[name] = resolved
    return declarations


def make_pseudo_element(element: Element, rules: list[Rule], variables: dict[str, str],
                        pseudo: str,
                        unsupported: list[tuple[str, int, str, str, str]] | None = None) -> Element | None:
    declarations = pseudo_declarations(element, rules, variables, pseudo)
    if not declarations:
        return None
    content = declarations.pop("content", "").strip()
    if content in {"none", "normal"}:
        return None
    text = None
    match = re.fullmatch(r"""(["'])(.*)\1""", content)
    attr_match = re.fullmatch(r"attr\(\s*([A-Za-z_][\w-]*)\s*\)", content)
    if match:
        text = match.group(2)
    elif attr_match:
        # attr() reads the element's own attribute, which is fixed at conversion time.
        text = element.attr(attr_match.group(1))
    elif content and unsupported is not None:
        entry = ("index.html", element.line, f"content: {content}",
                 f"{pseudo} content other than a quoted string is not converted", "ignored")
        if entry not in unsupported:
            unsupported.append(entry)
    if text is None and not any(name in declarations for name in PSEUDO_BOX_PROPERTIES):
        return None
    tag = "div" if any(name in declarations for name in PSEUDO_BOX_PROPERTIES) else "span"
    attrs = {"data-pseudo": pseudo, "style": ";".join(f"{name}:{value}" for name, value in declarations.items())}
    node = Element(tag, attrs, element.line, parent=element)
    if text:
        node.children.append(text)
    return node


def iter_elements(element: Element):
    yield element
    for child in element.children:
        if isinstance(child, Element):
            yield from iter_elements(child)


def hover_scope_split(selector: str, pseudo: str) -> tuple[str, str, str] | None:
    """Split `.card:hover .title` into its hovered part, its target and the combinator.

    The combinator is a space (descendant), `>` (child), `+` (next sibling) or `~` (any following
    sibling). `.card:hover .title` styles the title while the pointer is over the card. A compound
    directly after the state, such as `.card:hover.active`, returns None.
    """
    head, found, tail = selector.partition(pseudo)
    if not found:
        return None
    body = tail.lstrip()
    if body[:1] in (">", "+", "~"):
        combinator, body = body[0], body[1:].strip()
    elif tail[:1].isspace():
        combinator, body = " ", body.strip()
    else:
        return None
    if not body or re.search(r"[>+~]", body):
        return None
    return head.strip(), body, combinator


def sibling_elements_before(element: Element) -> list[Element]:
    """The element siblings that come before `element`, in document order."""
    if element.parent is None:
        return []
    earlier: list[Element] = []
    for child in element.parent.children:
        if child is element:
            break
        if isinstance(child, Element):
            earlier.append(child)
    return earlier


def related_scope_root(element: Element, head: str, combinator: str) -> Element | None:
    """The element whose hover state styles `element`, or None when no single one does."""
    if combinator == " ":
        scope_root = None
        ancestor = element.parent
        while ancestor is not None:
            if ancestor.tag != "document" and selector_matches(ancestor, head):
                scope_root = ancestor
            ancestor = ancestor.parent
        return scope_root
    if combinator == ">":
        parent = element.parent
        if parent is not None and parent.tag != "document" and selector_matches(parent, head):
            return parent
        return None
    candidates = sibling_elements_before(element)
    if combinator == "+":
        candidates = candidates[-1:]
    matched = [sibling for sibling in candidates if selector_matches(sibling, head)]
    return matched[0] if len(matched) == 1 else None


def hover_scope_matches(element: Element, rules: list[Rule], pseudo: str) -> list[tuple[Element, Rule]]:
    """Rules that style `element` while a related element is in the state, with that element.

    A descendant rule follows the outermost matching ancestor: the pointer is over some matching
    ancestor exactly when it is over the outermost one. A child rule follows the parent. A sibling
    rule follows the previous sibling (`+`), or the one earlier sibling that matches (`~`).
    """
    matches: list[tuple[Element, Rule]] = []
    for rule in rules:
        if pseudo not in rule.selector or rule.media_max is not None:
            continue
        split = hover_scope_split(rule.selector, pseudo)
        if split is None:
            continue
        head, target, combinator = split
        if not selector_matches(element, target):
            continue
        scope_root = related_scope_root(element, head, combinator)
        if scope_root is not None:
            matches.append((scope_root, rule))
    return matches


# Declarations a hover or active rule can carry into native state arguments. Every other
# declaration in a state rule is reported, not dropped.
STATE_VISUAL_PROPERTIES = frozenset({
    "background", "background-color", "border-color", "border-top-color", "border-right-color",
    "border-bottom-color", "border-left-color", "color", "opacity", "border-radius", "width", "height",
    "padding", "padding-top", "padding-right", "padding-bottom", "padding-left", "transform", "translate",
})
# Converted only on the box, column and row builders, which take the margin, size limit and shadow
# state arguments. The text and button builders do not.
STATE_EXTENDED_PROPERTIES = frozenset({
    "margin", "margin-top", "margin-right", "margin-bottom", "margin-left", "max-width", "max-height",
    "min-width", "min-height", "box-shadow",
})
# Hover and active each carry a text colour and a border colour in the native state.
STATE_HOVER_COLOURS = frozenset({
    "color", "border-color", "border-top-color", "border-right-color", "border-bottom-color",
    "border-left-color",
})


def report_state_property(style: Style, name: str, element: Element, prefix: str,
                          unsupported: list[tuple[str, int, str, str, str]], reason: str) -> None:
    file, line = style.origins.get(name, ("style.css", element.line))
    entry = (file, line, f"{name}: {style.get(name)}", f"{prefix} {reason}", "ignored")
    if entry not in unsupported:
        unsupported.append(entry)


def state_extended_args(args: list[str], style: Style, element: Element, prefix: str,
                        unsupported: list[tuple[str, int, str, str, str]]) -> None:
    layers = shadow_layers(style)
    outer = [layer for layer in layers if not layer[5]]
    if outer:
        color, offset_x, offset_y, blur, spread, _inset = outer[0]
        args.append(f"{prefix}ShadowColor = 0x{color:08X}")
        args.append(f"{prefix}ShadowX = {offset_x:.1f}")
        args.append(f"{prefix}ShadowY = {offset_y:.1f}")
        args.append(f"{prefix}ShadowBlur = {blur:.1f}")
        if spread:
            args.append(f"{prefix}ShadowSpread = {spread:.1f}")
        if len(layers) > 1:
            report_state_property(style, "box-shadow", element, prefix, unsupported,
                                  "keeps only its first outer shadow layer")
    elif layers:
        report_state_property(style, "box-shadow", element, prefix, unsupported,
                              "inset shadows are not converted")
    sides = ("top", "right", "bottom", "left")
    declared = [side for side in sides if "margin" in style.values or f"margin-{side}" in style.values]
    if declared:
        values = dict(zip(sides, margin_edges(style)))
        if len(declared) == 4 and len({round(value, 3) for value in values.values()}) == 1:
            args.append(f"{prefix}Margin = {values['top']:.1f}")
        else:
            for side in declared:
                args.append(f"{prefix}Margin{side.capitalize()} = {values[side]:.1f}")
    for prop, label in (("max-width", "MaxWidth"), ("max-height", "MaxHeight"),
                        ("min-width", "MinWidth"), ("min-height", "MinHeight")):
        if prop not in style.values:
            continue
        length = parse_length(style.get(prop, "").strip())
        if length is None or length < 0.0:
            report_state_property(style, prop, element, prefix, unsupported, "converts only a px length")
        else:
            args.append(f"{prefix}{label} = {length:.1f}")


def state_visual_args(element: Element, rules: list[Rule], variables: dict[str, str],
                      pseudo: str, prefix: str,
                      unsupported: list[tuple[str, int, str, str, str]], extended: bool = True) -> list[str]:
    style = state_style(element, rules, variables, pseudo, unsupported)
    scope_attr = {":hover": "hover_scope", ":active": "active_scope"}.get(pseudo, "")
    scope_key = getattr(element, scope_attr, "") if scope_attr else ""
    if scope_key:
        matches = hover_scope_matches(element, rules, pseudo)
        scope_root = matches[0][0] if matches else None
        for root, rule in matches:
            if root is not scope_root:
                entry = ("style.css", rule.declarations[0][2] if rule.declarations else element.line,
                         rule.selector, "names a second ancestor; only the first one converts", "ignored")
                if entry not in unsupported:
                    unsupported.append(entry)
                continue
            for name, value, line in rule.declarations:
                clean, _ = split_important(value)
                resolved, ok = resolve_vars(clean, variables)
                if ok:
                    style.values[name] = resolved
                    style.origins[name] = ("style.css", line)
    if not style.values:
        return []
    args: list[str] = []
    color = background(style, unsupported, "style.css", element.line) if (
        style.get("background") or style.get("background-color")) else None
    if color is not None:
        args.append(f"{prefix}FillColor = 0x{color:08X}")
    if prefix in ("hover", "active"):
        sides, side_problem = state_side_colours(style)
        if side_problem is not None:
            file, line = style.origins.get("border-color", ("style.css", element.line))
            unsupported.append((file, line, f"border-color: {side_problem}",
                                f"a {prefix} colour on one side is not a colour the engine paints",
                                "base colour on that side"))
        elif sides is not None:
            values = ", ".join(f"0x{value:08X}" for value in sides)
            args.append(f"{prefix}BorderSideColors = [{values}]")
        else:
            border_color, _ = state_border_color(style)
            if border_color is not None:
                args.append(f"{prefix}BorderColor = 0x{border_color:08X}")
        text = parse_color(style.get("color", ""))
        if text is not None:
            args.append(f"{prefix}TextColor = 0x{text:08X}")
    opacity_value = style.get("opacity", "").strip()
    if opacity_value:
        try:
            opacity = float(opacity_value[:-1]) / 100.0 if opacity_value.endswith("%") else float(opacity_value)
            if 0.0 <= opacity <= 1.0:
                args.append(f"{prefix}Opacity = {opacity:.4f}")
        except ValueError:
            pass
    radius_value = style.get("border-radius", "").strip()
    if radius_value:
        tokens = radius_value.split()
        radius = parse_length(tokens[0]) if "%" not in radius_value and len(set(tokens)) == 1 else None
        if radius is not None:
            args.append(f"{prefix}Radius = {radius:.1f}")
        else:
            report_state_property(style, "border-radius", element, prefix, unsupported,
                                  "takes one uniform px radius")
    for prop, label in (("width", "Width"), ("height", "Height")):
        declared = style.get(prop, "").strip()
        if not declared:
            continue
        length = parse_length(declared)
        if length is None:
            file, line = style.origins.get(prop, ("style.css", element.line))
            unsupported.append((file, line, f"{prop}: {declared}",
                                f"{prefix} {prop} is only converted as a length in px", "ignored"))
        else:
            args.append(f"{prefix}{label} = {length:.1f}")
    top, right, bottom, left = padding_edges(style)
    if any(value > 0.0 for value in (top, right, bottom, left)):
        if abs(top - right) < 0.01 and abs(top - bottom) < 0.01 and abs(top - left) < 0.01:
            args.append(f"{prefix}Padding = {top:.1f}")
        else:
            if top: args.append(f"{prefix}PaddingTop = {top:.1f}")
            if right: args.append(f"{prefix}PaddingRight = {right:.1f}")
            if bottom: args.append(f"{prefix}PaddingBottom = {bottom:.1f}")
            if left: args.append(f"{prefix}PaddingLeft = {left:.1f}")
    order_problem = transform_translates_after_turn(style)
    offsets = translate_offsets(style)
    if offsets is not None and not order_problem:
        if offsets[0]: args.append(f"{prefix}TranslateX = {offsets[0]:.1f}")
        if offsets[1]: args.append(f"{prefix}TranslateY = {offsets[1]:.1f}")
    if not order_problem:
        radians = transform_rotate(style)
        factor = transform_scale(style)
        if radians is None or factor is None:
            report_state_property(style, "transform", element, prefix, unsupported,
                                  "rotate and scale need one angle and one uniform scale")
        else:
            if radians: args.append(f"{prefix}Rotate = {radians:.6f}")
            if factor != 1.0: args.append(f"{prefix}VisualScale = {factor:.6f}")
    if prefix in ("hover", "active") and "flex-basis" in style.values:
        basis = style.get("flex-basis", "").strip().lower()
        if basis == "auto":
            # The framework reads -1 as unset and sends only values of 0 or more, so -2 selects auto.
            args.append(f"{prefix}FlexBasis = -2.0")
        else:
            length = parse_length(basis)
            if length is None or length < 0.0:
                report_state_property(style, "flex-basis", element, prefix, unsupported,
                                      "converts only a px length")
            else:
                args.append(f"{prefix}FlexBasis = {length:.1f}")
    if extended:
        state_extended_args(args, style, element, prefix, unsupported)
    if extended and scope_key:
        args.append(f'{prefix}Scope = "{scope_key}"')
        setattr(element, f"{scope_attr}_used", True)
    for name in style.values:
        value = style.get(name)
        if name in ("background", "background-color") and ("gradient(" in value or "url(" in value):
            report_state_property(style, name, element, prefix, unsupported,
                                  "gradient and image backgrounds have no native state fill")
        elif name == "transform" and re.search(r"skew|matrix|perspective", value, re.I):
            report_state_property(style, name, element, prefix, unsupported,
                                  "skew, matrix and perspective have no native state transform")
        elif name == "transform" and (foreign := transform_foreign_function(style)):
            report_state_property(style, name, element, prefix, unsupported,
                                  f"{foreign}() has no native state transform")
        elif name == "transform" and transform_translates_after_turn(style):
            report_state_property(style, name, element, prefix, unsupported,
                                  "a translate after a rotate or scale has no native state order")
        elif name in ("transform", "rotate", "scale"):
            continue  # rotate, scale and translate convert above
        elif name == "flex-basis" and prefix in ("hover", "active"):
            continue  # converts above
        elif name == "border" and prefix in ("hover", "active"):
            report_state_property(style, name, element, prefix, unsupported,
                                  f"width and style have no native {prefix} state, only the colour converts")
        elif name in STATE_HOVER_COLOURS:
            continue  # colours convert above; mixed sides are reported there
        elif name not in STATE_VISUAL_PROPERTIES and not (extended and name in STATE_EXTENDED_PROPERTIES):
            report_state_property(style, name, element, prefix, unsupported, "has no native state argument")
    return args


def background(style: Style, unsupported: list[tuple[str, int, str, str, str]], file: str, line: int) -> int | None:
    for name in ("background-color", "background"):
        value = style.get(name)
        if not value:
            continue
        if "gradient" in value:
            continue
        if "url(" in value:
            continue
        text = value.strip()
        if "(" in text and ")" in text:
            token = text[:text.find(")") + 1]
        else:
            token = text.split()[0]
        parsed = parse_color(token)
        if parsed is not None:
            return parsed
    return None


def background_url(style: Style) -> str | None:
    for name in ("background-image", "background"):
        value = style.get(name, "")
        if not value or "gradient" in value:
            continue
        match = re.search(r"url\(\s*['\"]?([^'\")]+)['\"]?\s*\)", value)
        if match:
            return match.group(1).strip()
    return None


BACKGROUND_POSITION_KEYWORDS = {"left", "right", "center", "top", "bottom"}


@dataclass(frozen=True)
class BackgroundAxis:
    """One axis of a background position.

    ``fraction`` carries the keyword/percentage placement relative to the free
    space between image and box, so callers that cannot resolve absolute
    offsets keep the previous object-position behavior.  ``length`` and
    ``expression`` carry an absolute offset; ``edge`` marks a trailing anchor
    whose offset is measured inward from the right or bottom edge.
    """

    fraction: float = 0.0
    length: float | None = None
    expression: str | None = None
    edge: str | None = None

    @property
    def absolute(self) -> bool:
        return self.length is not None or self.expression is not None


@dataclass(frozen=True)
class BackgroundPosition:
    x: BackgroundAxis = field(default_factory=BackgroundAxis)
    y: BackgroundAxis = field(default_factory=BackgroundAxis)
    text: str = ""
    unsupported: str | None = None


def background_position_tokens(value: str) -> list[str]:
    """Split a CSS value without breaking spaces inside calc() or gradients."""
    tokens: list[str] = []
    current: list[str] = []
    depth = 0
    for char in value:
        if char == "(":
            depth += 1
            current.append(char)
        elif char == ")":
            depth = max(0, depth - 1)
            current.append(char)
        elif depth == 0 and (char.isspace() or char in {"/", ","}):
            if current:
                tokens.append("".join(current))
                current = []
            if char in {"/", ","}:
                tokens.append(char)
        else:
            current.append(char)
    if current:
        tokens.append("".join(current))
    return tokens


def background_position_token(token: str) -> bool:
    low = token.lower()
    return (low in BACKGROUND_POSITION_KEYWORDS or low.endswith("%")
            or low.startswith(("calc(", "min(", "max(", "clamp("))
            or parse_length(low) is not None)


def background_position_source(style: Style) -> tuple[list[str], str]:
    value = style.get("background-position", "").strip()
    if value:
        return background_position_tokens(value), value
    shorthand = style.get("background", "").strip()
    if not shorthand:
        return [], ""
    before = re.sub(r"url\([^)]*\)", "", shorthand, flags=re.IGNORECASE)
    position: list[str] = []
    for token in background_position_tokens(before):
        if token in {"/", ","}:
            break
        if background_position_token(token):
            position.append(token)
    return position, " ".join(position)


def background_position_axis(token: str, horizontal: bool) -> BackgroundAxis | None:
    low = token.lower()
    if low == "center":
        return BackgroundAxis(0.5)
    if horizontal:
        if low == "left":
            return BackgroundAxis(0.0)
        if low == "right":
            return BackgroundAxis(1.0)
    else:
        if low == "top":
            return BackgroundAxis(0.0)
        if low == "bottom":
            return BackgroundAxis(1.0)
    if low.endswith("%"):
        try:
            return BackgroundAxis(float(low[:-1]) / 100.0)
        except ValueError:
            return None
    if low.startswith(("calc(", "min(", "max(", "clamp(")):
        if parse_length(low, 0.0) is None:
            return None
        return BackgroundAxis(expression=low)
    value = parse_length(low)
    if value is not None:
        return BackgroundAxis(length=value)
    return None


def background_edge_axis(anchor: str, token: str) -> BackgroundAxis | None:
    low = token.lower()
    if low.endswith("%"):
        try:
            fraction = float(low[:-1]) / 100.0
        except ValueError:
            return None
        # right 10% leaves the image at 90% of the free space from the left.
        return BackgroundAxis(fraction=1.0 - fraction)
    if low.startswith(("calc(", "min(", "max(", "clamp(")):
        if parse_length(low, 0.0) is None:
            return None
        return BackgroundAxis(fraction=1.0, expression=low, edge=anchor)
    value = parse_length(low)
    if value is not None:
        return BackgroundAxis(fraction=1.0, length=value, edge=anchor)
    return None


def background_four_value(tokens: list[str]) -> tuple[BackgroundAxis, BackgroundAxis] | None:
    horizontal = vertical = None
    for index in range(0, 4, 2):
        anchor = tokens[index].lower()
        if anchor not in {"right", "bottom"}:
            return None
        axis = background_edge_axis(anchor, tokens[index + 1])
        if axis is None:
            return None
        if anchor == "right":
            if horizontal is not None:
                return None
            horizontal = axis
        else:
            if vertical is not None:
                return None
            vertical = axis
    if horizontal is None or vertical is None:
        return None
    return horizontal, vertical


def legacy_background_axis(token: str) -> float | None:
    keywords = {"left": 0.0, "right": 1.0, "top": 0.0, "bottom": 1.0, "center": 0.5}
    if token in keywords:
        return keywords[token]
    if token.endswith("%"):
        try:
            return float(token[:-1]) / 100.0
        except ValueError:
            return None
    return None


def legacy_background_position(tokens: list[str]) -> tuple[BackgroundAxis, BackgroundAxis]:
    filtered = [token for token in tokens
                if token.lower() in BACKGROUND_POSITION_KEYWORDS or token.endswith("%")]
    if not filtered:
        return BackgroundAxis(0.0), BackgroundAxis(0.0)
    if len(filtered) >= 2:
        first, second = filtered[-2], filtered[-1]
        first_value = legacy_background_axis(first.lower())
        second_value = legacy_background_axis(second.lower())
        if first.lower() in {"top", "bottom"}:
            return (BackgroundAxis(second_value if second_value is not None else 0.0),
                    BackgroundAxis(first_value if first_value is not None else 0.0))
        return (BackgroundAxis(first_value if first_value is not None else 0.0),
                BackgroundAxis(second_value if second_value is not None else 0.0))
    token, value = filtered[0], legacy_background_axis(filtered[0].lower())
    if token.lower() in {"top", "bottom"}:
        return BackgroundAxis(0.5), BackgroundAxis(value if value is not None else 0.0)
    return BackgroundAxis(value if value is not None else 0.0), BackgroundAxis(0.5)


def background_position(style: Style) -> BackgroundPosition:
    tokens, text = background_position_source(style)
    if not tokens:
        return BackgroundPosition()
    if len(tokens) == 4:
        parsed = background_four_value(tokens)
        if parsed is not None:
            return BackgroundPosition(parsed[0], parsed[1], text)
        x, y = legacy_background_position(tokens)
        return BackgroundPosition(x, y, text,
                                  "four-value position supports right and bottom edge anchors only")
    if len(tokens) not in {1, 2}:
        x, y = legacy_background_position(tokens)
        return BackgroundPosition(x, y, text, "unsupported background-position syntax")
    if len(tokens) == 1:
        token = tokens[0].lower()
        if token in {"top", "bottom"}:
            y = background_position_axis(token, False) or BackgroundAxis(0.0)
            return BackgroundPosition(BackgroundAxis(0.5), y, text)
        x = background_position_axis(token, True) or BackgroundAxis(0.0)
        return BackgroundPosition(x, BackgroundAxis(0.5), text)
    first, second = tokens
    if first.lower() in {"top", "bottom"}:
        y = background_position_axis(first, False) or BackgroundAxis(0.0)
        x = background_position_axis(second, True) or BackgroundAxis(0.0)
    else:
        x = background_position_axis(first, True) or BackgroundAxis(0.0)
        y = background_position_axis(second, False) or BackgroundAxis(0.0)
    return BackgroundPosition(x, y, text)


def background_offset_literal(value: float) -> str:
    """Format a background-child inset so the framework does not drop zero.

    The renderer only emits nonzero left/top values, and an omitted value falls
    back to the static content origin. A background layer starts at the padding
    box origin, so an exact zero needs a sub-pixel nudge to be emitted.
    """
    if abs(value) < 0.05:
        return "0.01"
    return f"{value:.1f}"


def background_axis_offset(axis: BackgroundAxis, image_size: float, box_size: float) -> float:
    free = box_size - image_size
    value = axis.length
    if value is None and axis.expression is not None:
        value = parse_length(axis.expression, free)
    if value is not None:
        if axis.edge in {"right", "bottom"}:
            return free - value
        return value
    return free * axis.fraction


def background_explicit_size(style: Style, width: float, height: float) -> tuple[float, float] | None:
    raw = style.get("background-size", "").strip().lower()
    if not raw:
        shorthand = style.get("background", "").lower()
        match = re.search(r"/\s*([0-9.]+(?:px|%))\s+([0-9.]+(?:px|%))", shorthand)
        if not match:
            return None
        raw = f"{match.group(1)} {match.group(2)}"
    parts = raw.split()
    if len(parts) != 2:
        return None
    values = []
    for part in parts:
        if part.endswith("%"):
            try:
                values.append(float(part[:-1]) / 100.0)
            except ValueError:
                return None
        elif part.endswith("px"):
            try:
                values.append(float(part[:-2]))
            except ValueError:
                return None
        else:
            return None
    w = values[0] * width if parts[0].endswith("%") else values[0]
    h = values[1] * height if parts[1].endswith("%") else values[1]
    if w <= 0.0 or h <= 0.0:
        return None
    return w, h


def background_fit(style: Style) -> int:
    size = style.get("background-size", "").strip().lower()
    shorthand = style.get("background", "").lower()
    if size == "cover" or re.search(r"/\s*cover(?:\s|$)", shorthand):
        return 1
    if size == "contain" or re.search(r"/\s*contain(?:\s|$)", shorthand):
        return 2
    if size in {"100% 100%", "100%"} or re.search(r"/\s*100%\s+100%(?:\s|$)", shorthand):
        return 0
    return 1


REPEAT_KEYWORDS = ("repeat", "repeat-x", "repeat-y", "no-repeat", "space", "round")
# The public IMAGE_REPEAT mode covers every pair of per-axis styles. 0-3 keep
# the original repeat/no-repeat codes; 4-15 add space and round in both axes
# and all mixed combinations.
REPEAT_CODE = {
    "no-repeat": 0,
    "repeat": 1,
    "repeat-x": 2,
    "repeat-y": 3,
    "space": 4,
    "round": 5,
    "space no-repeat": 6,
    "no-repeat space": 7,
    "round no-repeat": 8,
    "no-repeat round": 9,
    "space round": 10,
    "round space": 11,
    "space repeat": 12,
    "repeat space": 13,
    "round repeat": 14,
    "repeat round": 15,
}


@dataclass(frozen=True)
class BackgroundTiling:
    """A resolved CSS background tile: size and first-tile origin in px."""

    tile_width: float
    tile_height: float
    offset_x: float
    offset_y: float


def svg_preserves_aspect(path: Path) -> bool:
    """True when an SVG scales with preserveAspectRatio instead of stretching.

    A viewBox opts into uniform scaling; without one the user units map
    directly to the background tile and Chromium stretches the drawing.
    """
    if path.suffix.lower() != ".svg":
        return False
    try:
        head = path.read_text(encoding="utf-8", errors="ignore")[:4096]
    except OSError:
        return False
    tag = re.search(r"<svg\b[^>]*>", head, re.IGNORECASE | re.DOTALL)
    if tag is None:
        return False
    root = tag.group(0)
    if re.search(r"preserveAspectRatio\s*=\s*[\"']\s*none", root, re.IGNORECASE):
        return False
    return re.search(r"viewBox\s*=", root, re.IGNORECASE) is not None


def image_intrinsic_size(path: Path) -> tuple[float, float] | None:
    """Read intrinsic dimensions from the asset header, without rasterizing.

    CSS background-size auto and cover/contain need the concrete object size.
    PNG IHDR and SVG width/height cover the declared image subset; anything
    else reports an unsupported tile rather than guessing.
    """
    try:
        with path.open("rb") as handle:
            head = handle.read(4096)
    except OSError:
        return None
    if head[:8] == b"\x89PNG\r\n\x1a\n" and head[12:16] == b"IHDR" and len(head) >= 24:
        width, height = struct.unpack(">II", head[16:24])
        return (float(width), float(height)) if width and height else None
    if path.suffix.lower() != ".svg" and not head.lstrip().startswith(b"<"):
        return None
    text = head.decode("utf-8", "ignore")
    match = re.search(r"<svg\b[^>]*>", text, re.IGNORECASE | re.DOTALL)
    if match is None:
        return None
    tag = match.group(0)

    def attribute(name: str) -> float | None:
        found = re.search(rf"\b{name}\s*=\s*(['\"])([^'\"]*)\1", tag, re.IGNORECASE)
        if found is None:
            return None
        value = re.fullmatch(r"\s*([0-9]*\.?[0-9]+)(?:px)?\s*", found.group(2))
        if value is None or float(value.group(1)) <= 0:
            return None
        return float(value.group(1))

    width = attribute("width")
    height = attribute("height")
    if width is not None and height is not None:
        return width, height
    return None


def background_repeat_mode(style: Style) -> tuple[str, str]:
    """Return the explicit repeat mode and its source text.

    An omitted declaration returns ("", ""). Two-keyword forms collapse to
    their single-axis equivalent. Unknown combinations return "unsupported"
    so the converter can report them instead of drawing a silent cover.
    """
    value = style.get("background-repeat", "").strip().lower()
    if value:
        tokens = value.split(",")[0].split()
        text = " ".join(tokens)
    else:
        shorthand = style.get("background", "").strip().lower()
        if not shorthand:
            return "", ""
        tokens = [token for token in background_position_tokens(shorthand)
                  if token in REPEAT_KEYWORDS]
        text = " ".join(tokens)
    if not tokens:
        return "", ""
    if len(tokens) == 1 and tokens[0] in REPEAT_KEYWORDS:
        return tokens[0], text
    if len(tokens) == 2:
        combined = {
            ("repeat", "repeat"): "repeat",
            ("repeat", "no-repeat"): "repeat-x",
            ("no-repeat", "repeat"): "repeat-y",
            ("no-repeat", "no-repeat"): "no-repeat",
            ("space", "space"): "space",
            ("round", "round"): "round",
        }.get((tokens[0], tokens[1]))
        if combined is not None:
            return combined, text
        if all(token in {"repeat", "no-repeat", "space", "round"} for token in tokens):
            return f"{tokens[0]} {tokens[1]}", text
    return "unsupported", text


def background_size_source(style: Style) -> str:
    """Return the first layer's background-size value, including shorthand."""
    value = style.get("background-size", "").strip().lower()
    if value:
        return value.split(",")[0].strip()
    shorthand = style.get("background", "").strip().lower()
    if not shorthand:
        return ""
    tokens = background_position_tokens(shorthand)
    if "/" not in tokens:
        return ""
    sizes: list[str] = []
    for token in tokens[tokens.index("/") + 1:]:
        low = token.lower()
        if (low in {"auto", "cover", "contain"} or low.endswith(("%", "px"))
                or low.startswith(("calc(", "min(", "max(", "clamp("))):
            sizes.append(token)
            if len(sizes) == 2:
                break
        else:
            break
    return " ".join(sizes)


def background_tile_size(style: Style, width: float, height: float,
                         intrinsic: tuple[float, float] | None) -> tuple[float, float] | None:
    """Resolve background-size to a tile size in CSS pixels.

    Supports two-value px/% sizes, single-value sizes with an auto axis, auto
    (intrinsic) size, and cover/contain. calc() and other forms return None
    so the caller reports them rather than approximating.
    """
    raw = background_size_source(style) or "auto"
    tokens = raw.split()
    if not tokens or len(tokens) > 2:
        return None
    intrinsic_width, intrinsic_height = intrinsic if intrinsic is not None else (None, None)
    if len(tokens) == 1 and tokens[0] in {"cover", "contain"}:
        if not intrinsic_width or not intrinsic_height:
            return None
        if tokens[0] == "cover":
            scale = max(width / intrinsic_width, height / intrinsic_height)
        else:
            scale = min(width / intrinsic_width, height / intrinsic_height)
        return intrinsic_width * scale, intrinsic_height * scale
    if len(tokens) == 1:
        tokens = [tokens[0], "auto"]

    def axis(token: str, basis: float) -> float | None:
        low = token.lower()
        if low == "auto":
            return None
        if low.endswith("%"):
            try:
                return basis * float(low[:-1]) / 100.0
            except ValueError:
                return None
        return parse_length(low)

    tile_width = axis(tokens[0], width)
    tile_height = axis(tokens[1], height)
    if tile_width is None and tile_height is None:
        if not intrinsic_width or not intrinsic_height:
            return None
        return intrinsic_width, intrinsic_height
    if tile_width is None:
        if not intrinsic_width or not intrinsic_height or not tile_height:
            return None
        tile_width = tile_height * intrinsic_width / intrinsic_height
    elif tile_height is None:
        if not intrinsic_width or not intrinsic_height or not tile_width:
            return None
        tile_height = tile_width * intrinsic_height / intrinsic_width
    if tile_width <= 0.0 or tile_height <= 0.0:
        return None
    return tile_width, tile_height


def background_tiling(style: Style, asset: Path, width: float,
                      height: float) -> tuple[BackgroundTiling | None, str | None]:
    """Resolve a repeat-mode background to tile size and first-tile offset."""
    intrinsic = image_intrinsic_size(asset)
    tile = background_tile_size(style, width, height, intrinsic)
    if tile is None:
        size_text = background_size_source(style) or "auto"
        return None, f"background-size: {size_text} cannot resolve to a tile for tiling"
    position = background_position(style)
    if position.unsupported:
        return None, position.unsupported
    free_x = width - tile[0]
    free_y = height - tile[1]
    if position.x.expression is not None and parse_length(position.x.expression, free_x) is None:
        return None, f"background-position: {position.text} cannot resolve to a tile offset"
    if position.y.expression is not None and parse_length(position.y.expression, free_y) is None:
        return None, f"background-position: {position.text} cannot resolve to a tile offset"
    return BackgroundTiling(tile[0], tile[1],
                            background_axis_offset(position.x, tile[0], width),
                            background_axis_offset(position.y, tile[1], height)), None


def clips_overflow(style: Style) -> bool:
    for name in ("overflow", "overflow-x", "overflow-y"):
        value = style.get(name, "").strip()
        if value in {"hidden", "clip"}:
            return True
    return False


@dataclass
class ClipInset:
    top: float
    right: float
    bottom: float
    left: float


@dataclass
class ClipCircle:
    center_x: float
    center_y: float
    radius: float


@dataclass
class ClipPathPlan:
    """A resolved clip-path shape. `issue` marks an unsupported declaration."""

    kind: str
    inset: ClipInset | None = None
    circle: ClipCircle | None = None
    issue: str | None = None


def split_top_level_keyword(value: str, keyword: str) -> tuple[str, str | None]:
    """Split on a top-level word such as the `at` in circle()."""
    depth = 0
    index = 0
    lower = value.lower()
    while index < len(value):
        char = value[index]
        if char == "(":
            depth += 1
        elif char == ")":
            depth = max(0, depth - 1)
        elif depth == 0 and lower.startswith(keyword, index):
            before = value[index - 1] if index > 0 else " "
            after = value[index + len(keyword)] if index + len(keyword) < len(value) else " "
            if before.isspace() and after.isspace():
                return value[:index].strip(), value[index + len(keyword):].strip()
        index += 1
    return value.strip(), None


def clip_position_axis(token: str, basis: float, axis: str) -> float | None:
    """Resolve one `at` position component to CSS pixels."""
    lower = token.lower()
    keyword = {"x": {"left": 0.0, "center": 0.5, "right": 1.0},
               "y": {"top": 0.0, "center": 0.5, "bottom": 1.0}}[axis].get(lower)
    if keyword is not None:
        return basis * keyword
    return parse_length(token, basis)


def parse_clip_circle(inner: str, width: float | None,
                      height: float | None) -> ClipPathPlan:
    radius_text, position_text = split_top_level_keyword(inner, "at")
    if not radius_text:
        radius_text = "closest-side"
    radius_tokens = _split_ws_top_level(radius_text)
    if len(radius_tokens) != 1:
        return ClipPathPlan("none", issue="circle() needs one radius value")
    if width is None or height is None:
        return ClipPathPlan("none", issue="circle() needs a definite box size")

    center_x, center_y = width / 2.0, height / 2.0
    if position_text is not None:
        position_tokens = _split_ws_top_level(position_text)
        if len(position_tokens) == 1:
            if position_tokens[0].lower() == "center":
                center_x, center_y = width / 2.0, height / 2.0
            else:
                resolved = parse_length(position_tokens[0], width)
                if resolved is None:
                    return ClipPathPlan("none", issue=f"circle() position {position_text} cannot resolve")
                center_x, center_y = resolved, height / 2.0
        elif len(position_tokens) == 2:
            first, second = position_tokens[0].lower(), position_tokens[1].lower()
            if first in {"top", "bottom"} or second in {"left", "right"}:
                position_tokens = [position_tokens[1], position_tokens[0]]
            resolved_x = clip_position_axis(position_tokens[0], width, "x")
            resolved_y = clip_position_axis(position_tokens[1], height, "y")
            if resolved_x is None or resolved_y is None:
                return ClipPathPlan("none", issue=f"circle() position {position_text} cannot resolve")
            center_x, center_y = resolved_x, resolved_y
        else:
            return ClipPathPlan("none", issue=f"circle() position {position_text} is outside the subset")

    radius_token = radius_tokens[0].lower()
    # CSS resolves circle percentage radii against sqrt(w^2 + h^2) / sqrt(2).
    diagonal = (width * width + height * height) ** 0.5 / (2.0 ** 0.5)
    distances = (center_x, width - center_x, center_y, height - center_y)
    if radius_token == "closest-side":
        radius = min(distances)
    elif radius_token == "farthest-side":
        radius = max(distances)
    else:
        radius = parse_length(radius_tokens[0], diagonal)
    if radius is None:
        return ClipPathPlan("none", issue=f"circle() radius {radius_tokens[0]} cannot resolve to a length")
    if radius < 0.0:
        return ClipPathPlan("none", issue="negative circle() radii are outside the declared subset")
    return ClipPathPlan("circle", circle=ClipCircle(center_x, center_y, radius))


BACKDROP_FUNCTION = re.compile(r"([a-zA-Z-]+)\(([^()]*)\)")


COLOUR_BACKDROP_FUNCTIONS = {"brightness", "contrast", "grayscale", "hue-rotate", "invert",
                             "opacity", "saturate", "sepia"}


@dataclass
class BackdropFilter:
    """The parts of a backdrop-filter list that the engine reproduces.

    `saturate` is set when saturate() is the only colour function; it keeps its
    own engine prop. `matrix` holds the composed colour function as a row-major
    3x3 matrix followed by its offset (c' = M c + o), when functions combine.
    """

    blur: float = 0.0
    saturate: float | None = None
    matrix: list[float] | None = None
    issues: list[str] = field(default_factory=list)


def parse_saturate_factor(argument: str) -> float | None:
    text = argument.strip().lower()
    if not text:
        return 1.0
    try:
        if text.endswith("%"):
            return float(text[:-1]) / 100.0
        return float(text)
    except ValueError:
        return None


def parse_amount(argument: str, default: float, upper: float | None) -> float | None:
    """A filter amount, as a number or a percentage. Negative amounts are refused."""
    text = argument.strip().lower()
    if not text:
        return default
    try:
        amount = float(text[:-1]) / 100.0 if text.endswith("%") else float(text)
    except ValueError:
        return None
    if amount < 0.0:
        return None
    return min(amount, upper) if upper is not None else amount


def parse_hue_angle(argument: str) -> float | None:
    """An angle for hue-rotate() in degrees: deg, grad, rad or turn. A bare zero is accepted."""
    text = argument.strip().lower()
    if not text:
        return 0.0
    for suffix, degrees in (("deg", 1.0), ("grad", 0.9), ("rad", 180.0 / math.pi), ("turn", 360.0)):
        if text.endswith(suffix):
            try:
                return float(text[: -len(suffix)]) * degrees
            except ValueError:
                return None
    try:
        return 0.0 if float(text) == 0.0 else None
    except ValueError:
        return None


def colour_identity() -> list[list[float]]:
    return [[1.0, 0.0, 0.0, 0.0], [0.0, 1.0, 0.0, 0.0], [0.0, 0.0, 1.0, 0.0], [0.0, 0.0, 0.0, 1.0]]


def colour_rgb(m: list[list[float]]) -> list[list[float]]:
    """A 3x3 colour matrix with no offset, as a 4x4 matrix on [r, g, b, 1]."""
    return [[m[0][0], m[0][1], m[0][2], 0.0], [m[1][0], m[1][1], m[1][2], 0.0],
            [m[2][0], m[2][1], m[2][2], 0.0], [0.0, 0.0, 0.0, 1.0]]


def matmul4(left: list[list[float]], right: list[list[float]]) -> list[list[float]]:
    return [[sum(left[i][k] * right[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def colour_step(name: str, argument: str) -> list[list[float]] | None:
    """One colour function as a 4x4 matrix, or None when its argument is invalid.

    The matrices are the Filter Effects definitions, applied to sRGB values the
    way CSS applies them. Amounts clamp to the range the spec defines.
    """
    if name == "opacity":
        # An opaque backdrop draws the same pixels at any alpha, so the function adds nothing.
        return colour_identity() if parse_amount(argument, 1.0, 1.0) is not None else None
    if name == "saturate":
        s = parse_saturate_factor(argument)
        if s is None or s < 0.0:
            return None
        return colour_rgb([[0.213 + 0.787 * s, 0.715 - 0.715 * s, 0.072 - 0.072 * s],
                           [0.213 - 0.213 * s, 0.715 + 0.285 * s, 0.072 - 0.072 * s],
                           [0.213 - 0.213 * s, 0.715 - 0.715 * s, 0.072 + 0.928 * s]])
    if name == "brightness":
        b = parse_amount(argument, 1.0, None)
        return None if b is None else colour_rgb([[b, 0.0, 0.0], [0.0, b, 0.0], [0.0, 0.0, b]])
    if name == "contrast":
        c = parse_amount(argument, 1.0, None)
        if c is None:
            return None
        offset = (1.0 - c) / 2.0
        return [[c, 0.0, 0.0, offset], [0.0, c, 0.0, offset], [0.0, 0.0, c, offset], [0.0, 0.0, 0.0, 1.0]]
    if name == "grayscale":
        g = parse_amount(argument, 1.0, 1.0)
        if g is None:
            return None
        k = 1.0 - g
        return colour_rgb([[0.2126 + 0.7874 * k, 0.7152 - 0.7152 * k, 0.0722 - 0.0722 * k],
                           [0.2126 - 0.2126 * k, 0.7152 + 0.2848 * k, 0.0722 - 0.0722 * k],
                           [0.2126 - 0.2126 * k, 0.7152 - 0.7152 * k, 0.0722 + 0.9278 * k]])
    if name == "sepia":
        s = parse_amount(argument, 1.0, 1.0)
        if s is None:
            return None
        k = 1.0 - s
        return colour_rgb([[0.393 + 0.607 * k, 0.769 - 0.769 * k, 0.189 - 0.189 * k],
                           [0.349 - 0.349 * k, 0.686 + 0.314 * k, 0.168 - 0.168 * k],
                           [0.272 - 0.272 * k, 0.534 - 0.534 * k, 0.131 + 0.869 * k]])
    if name == "hue-rotate":
        degrees = parse_hue_angle(argument)
        if degrees is None:
            return None
        c = math.cos(math.radians(degrees))
        s = math.sin(math.radians(degrees))
        return colour_rgb([[0.213 + c * 0.787 - s * 0.213, 0.715 - c * 0.715 - s * 0.715,
                            0.072 - c * 0.072 + s * 0.928],
                           [0.213 - c * 0.213 + s * 0.143, 0.715 + c * 0.285 + s * 0.140,
                            0.072 - c * 0.072 - s * 0.283],
                           [0.213 - c * 0.213 - s * 0.787, 0.715 - c * 0.715 + s * 0.715,
                            0.072 + c * 0.928 + s * 0.072]])
    if name == "invert":
        i = parse_amount(argument, 1.0, 1.0)
        if i is None:
            return None
        d = 1.0 - 2.0 * i
        return [[d, 0.0, 0.0, i], [0.0, d, 0.0, i], [0.0, 0.0, d, i], [0.0, 0.0, 0.0, 1.0]]
    return None


def parse_backdrop_filter(value: str) -> BackdropFilter:
    """Read blur() and the colour functions from a backdrop-filter value.

    Blurs add in quadrature, as Gaussian variances do. Colour functions compose
    in order into one matrix per pixel. A lone saturate() keeps its own prop.
    Functions with no engine equivalent (url(), drop-shadow()) and invalid
    arguments come back as issues.
    """
    plan = BackdropFilter()
    text = value.strip()
    if not text or text.lower() == "none":
        return plan
    leftover = BACKDROP_FUNCTION.sub(" ", text).strip()
    if leftover:
        plan.issues.append(f"unsupported syntax: {leftover}")
    blur_variance = 0.0
    names: list[str] = []
    saturate_factor: float | None = None
    total = colour_identity()
    for name, argument in BACKDROP_FUNCTION.findall(text):
        name = name.lower()
        argument = argument.strip()
        if name == "blur":
            length = parse_length(argument) if argument else 0.0
            if length is None or length < 0.0:
                plan.issues.append(f"blur({argument}) is not a length")
                continue
            blur_variance += length * length
            continue
        if name not in COLOUR_BACKDROP_FUNCTIONS:
            plan.issues.append(f"{name}() has no engine equivalent")
            continue
        step = colour_step(name, argument)
        if step is None:
            plan.issues.append(f"{name}({argument}) is not a valid amount")
            continue
        if name == "saturate":
            saturate_factor = parse_saturate_factor(argument)
        names.append(name)
        total = matmul4(step, total)
    plan.blur = blur_variance ** 0.5
    if names == ["saturate"]:
        plan.saturate = saturate_factor
    elif any(abs(total[i][j] - colour_identity()[i][j]) > 1e-9 for i in range(3) for j in range(4)):
        plan.matrix = ([round(total[i][j], 6) + 0.0 for i in range(3) for j in range(3)] +
                       [round(total[i][3], 6) + 0.0 for i in range(3)])
    return plan


def parse_clip_path(value: str, width: float | None, height: float | None) -> ClipPathPlan:
    """Parse the supported inset() and circle() subsets.

    Inset lengths resolve against the border box (top/bottom against its
    height, left/right against its width). Circles resolve to a centre and
    radius in px; the emitter keeps the exact circle, never an ellipse.
    """
    text = value.strip()
    lower = text.lower()
    if not lower or lower == "none":
        return ClipPathPlan("none")
    if lower.startswith("inset(") and lower.endswith(")"):
        inner = text[6:-1].strip()
        tokens = _split_ws_top_level(inner)
        if any(token.lower() == "round" for token in tokens):
            return ClipPathPlan("none", issue="inset() with rounded corners is outside the declared subset")
        if not 1 <= len(tokens) <= 4:
            return ClipPathPlan("none", issue="inset() needs one to four edge lengths")
        if len(tokens) == 1:
            raw = [tokens[0]] * 4
        elif len(tokens) == 2:
            raw = [tokens[0], tokens[1], tokens[0], tokens[1]]
        elif len(tokens) == 3:
            raw = [tokens[0], tokens[1], tokens[2], tokens[1]]
        else:
            raw = list(tokens)
        values: list[float] = []
        for index, token in enumerate(raw):
            basis = height if index in (0, 2) else width
            parsed = parse_length(token, basis)
            if parsed is None:
                return ClipPathPlan("none", issue=f"inset() edge {token} cannot resolve to a length")
            if parsed < 0.0:
                return ClipPathPlan("none", issue="negative inset() edges are outside the declared subset")
            values.append(parsed)
        return ClipPathPlan("inset", inset=ClipInset(values[0], values[1], values[2], values[3]))
    if lower.startswith("circle(") and lower.endswith(")"):
        return parse_clip_circle(text[7:-1].strip(), width, height)
    return ClipPathPlan("none", issue="only inset() and circle() are converted")


def split_call_args(text: str) -> list[str]:
    """Split a call's argument list on top-level commas, respecting strings."""
    parts: list[str] = []
    depth = 0
    quote: str | None = None
    escaped = False
    start = 0
    for index, char in enumerate(text):
        if quote is not None:
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == quote:
                quote = None
        elif char in "\"'":
            quote = char
        elif char in "([{":
            depth += 1
        elif char in ")]}":
            depth = max(0, depth - 1)
        elif char == "," and depth == 0:
            parts.append(text[start:index])
            start = index + 1
    parts.append(text[start:])
    return parts


def call_arg_values(parts: list[str]) -> dict[str, str]:
    values: dict[str, str] = {}
    for part in parts:
        name, separator, raw = part.partition(" = ")
        if separator:
            values[name.strip()] = raw.strip()
    return values


def numeric_arg(values: dict[str, str], name: str) -> float | None:
    raw = values.get(name)
    if raw is None:
        return None
    try:
        return float(raw)
    except ValueError:
        return None


def parent_is_flex_item(element: Element, rules: list[Rule], variables: dict[str, str],
                       unsupported: list[tuple[str, int, str, str, str]]) -> bool:
    if element.parent is None:
        return False
    parent = declared_style(element.parent, rules, variables, 0, unsupported, "style.css")
    display = parent.get("display", "").strip()
    return display in {"flex", "inline-flex", "grid", "inline-grid"}


def aspect_ratio_value(style: Style) -> float | None:
    raw = style.get("aspect-ratio", "").replace(" ", "")
    if not raw or raw == "auto":
        return None
    parts = raw.split("/")
    try:
        left = float(parts[0])
        right = float(parts[1]) if len(parts) > 1 else 1.0
    except (ValueError, IndexError):
        return None
    if left <= 0.0 or right <= 0.0:
        return None
    return left / right


def gradient_angle(text: str, width: float | None = None, height: float | None = None) -> float:
    lowered = text.lower()
    direction = re.search(r"to\s+((?:left|right|top|bottom)(?:\s+(?:left|right|top|bottom))?)", lowered)
    if direction:
        tokens = set(direction.group(1).split())
        horizontal = "right" if "right" in tokens else ("left" if "left" in tokens else "")
        vertical = "top" if "top" in tokens else ("bottom" if "bottom" in tokens else "")
        if horizontal and vertical:
            if width is None or height is None:
                return {"top right": 45.0, "bottom right": 135.0,
                        "bottom left": 225.0, "top left": 315.0}[f"{vertical} {horizontal}"]
            base = math.degrees(math.atan2(width, height))
            if vertical == "top" and horizontal == "right":
                return 90.0 - base
            if vertical == "bottom" and horizontal == "right":
                return 90.0 + base
            if vertical == "bottom" and horizontal == "left":
                return 270.0 - base
            return 270.0 + base
        if horizontal:
            return 90.0 if horizontal == "right" else 270.0
        return 180.0 if vertical == "bottom" else 0.0
    match = re.search(r"(-?[0-9.]+)deg", lowered)
    return float(match.group(1)) if match else 180.0


def radial_size(style: Style) -> int:
    value = style.get("background-image") or style.get("background") or ""
    match = re.search(r"radial-gradient\(([^,)]*)", value)
    if not match:
        return 0
    prelude = match.group(1).lower()
    if "closest-side" in prelude:
        return 1
    if "closest-corner" in prelude:
        return 2
    if "farthest-side" in prelude:
        return 3
    return 0


def radial_ellipse(style: Style) -> bool:
    value = style.get("background-image") or style.get("background") or ""
    match = re.search(r"radial-gradient\(([^,)]*)", value)
    if not match:
        return False
    prelude = match.group(1).lower()
    return "circle" not in prelude


def gradient_center(style: Style) -> tuple[float, float]:
    value = style.get("background-image") or style.get("background") or ""
    match = re.search(r"(?:radial|conic)-gradient\([^)]*?at\s+([^,)]+)", value)
    if not match:
        return 0.5, 0.5
    tokens = match.group(1).split()
    def axis(token: str) -> float | None:
        if token in {"left", "top"}:
            return 0.0
        if token in {"right", "bottom"}:
            return 1.0
        if token == "center":
            return 0.5
        if token.endswith("%"):
            try:
                return float(token[:-1]) / 100.0
            except ValueError:
                return None
        return None
    if len(tokens) == 1:
        if tokens[0] in {"top", "bottom"}:
            y = axis(tokens[0])
            return 0.5, y if y is not None else 0.5
        x = axis(tokens[0])
        return (x if x is not None else 0.5), 0.5
    first, second = axis(tokens[0]), axis(tokens[1])
    if tokens[0] in {"top", "bottom"} and tokens[1] in {"left", "right"}:
        return (second if second is not None else 0.5), (first if first is not None else 0.5)
    return (first if first is not None else 0.5), (second if second is not None else 0.5)


def gradient_multi(style: Style) -> dict | None:
    value = style.get("background-image") or style.get("background") or ""
    layers = paint_layers(value)
    if len(layers) != 1:
        return None
    kind, args = layers[0]
    if kind not in {"linear", "radial"}:
        return None
    prelude, stops = paint_stops(args, 1.0)
    points = []
    for color, start, end in stops:
        points.append((color, start))
        if end > start + 1e-9:
            points.append((color, end))
    if not points or points[0][1] < -1e-9:
        return None
    # CSS extends the first and last colours to the ends of the gradient line.
    if points[0][1] > 1e-9:
        points.insert(0, (points[0][0], 0.0))
    if points[-1][1] < 1.0 - 1e-9:
        points.append((points[-1][0], 1.0))
    # The engine has four colour slots: first, second, third and last. Two stops at one position
    # make a hard edge between the second and third slots, which the shader evaluates as c then d.
    if len(points) < 3 or len(points) > 4 or any(position > 1.0 for _color, position in points):
        return None
    positions = [position for _color, position in points]
    if any(positions[index] > positions[index + 1] for index in range(len(positions) - 1)):
        return None
    if not 0.0 < positions[1] < 1.0 or (len(points) == 4 and positions[2] >= 1.0):
        return None
    colors = [((int(color[0]) << 24) | (int(color[1]) << 16) | (int(color[2]) << 8) |
               int(round(color[3] * 255.0))) for color, _position in points]
    result = {"a": colors[0], "b": colors[-1], "c": colors[1], "d": colors[2],
              "cp": positions[1], "dp": positions[2],
              "mode": 2 if kind == "radial" else 1}
    result["angle"] = gradient_angle(prelude)
    result["prelude"] = prelude
    result["cx"], result["cy"] = gradient_center(style)
    return result


def raw_gradient_layers(value: str) -> list[str]:
    layers = []
    index = 0
    while True:
        start = value.find("gradient(", index)
        if start < 0:
            break
        open_at = start + len("gradient")
        depth = 0
        end = -1
        for at in range(open_at, len(value)):
            if value[at] == "(":
                depth += 1
            elif value[at] == ")":
                depth -= 1
                if depth == 0:
                    end = at + 1
                    break
        if end < 0:
            break
        prefix_start = start
        while prefix_start > 0 and (value[prefix_start - 1].isalnum() or value[prefix_start - 1] in "-_"):
            prefix_start -= 1
        layers.append(value[prefix_start:end])
        index = end
    return layers


def conic_gradient_args(style: Style, value: str) -> list[str] | None:
    layers = paint_layers(value)
    conics = [(kind, body) for kind, body in layers if kind == "conic"]
    if len(conics) != 1:
        return None
    _kind, body = conics[0]
    # Colour functions such as hsl(0 100% 50%) carry percentages of their own. Only stop
    # positions outside them make a conic with explicit (hard) stops.
    outside_colours = body
    while True:
        stripped = re.sub(r"[a-zA-Z-]+\([^()]*\)", "", outside_colours)
        if stripped == outside_colours:
            break
        outside_colours = stripped
    if re.search(r"[0-9.]+(?:deg|%|px)", re.sub(r"from\s+-?[0-9.]+deg", "", outside_colours)):
        return None
    prelude, stops = paint_stops(body, 1.0)
    if not stops or len(stops) > 4:
        return None
    entries = []
    for color, start, _end in stops:
        entries.append((color, max(0.0, min(1.0, start))))
    if len(entries) < 2:
        return None
    def literal(rgba) -> str:
        r, g, b, a = rgba
        return f"0x{int(round(r)):02X}{int(round(g)):02X}{int(round(b)):02X}{int(round(a * 255.0)):02X}"
    args = []
    if len(entries) == 2:
        args.extend([f"gradientA = {literal(entries[0][0])}", f"gradientB = {literal(entries[1][0])}"])
    elif len(entries) == 3:
        args.extend([f"gradientA = {literal(entries[0][0])}", f"gradientB = {literal(entries[2][0])}",
                     f"gradientC = {literal(entries[1][0])}", f"gradientCPos = {entries[1][1]:.4f}"])
    else:
        args.extend([f"gradientA = {literal(entries[0][0])}", f"gradientB = {literal(entries[3][0])}",
                     f"gradientC = {literal(entries[1][0])}", f"gradientD = {literal(entries[2][0])}",
                     f"gradientCPos = {entries[1][1]:.4f}", f"gradientDPos = {entries[2][1]:.4f}"])
    angle_match = re.search(r"from\s+(-?[0-9.]+)deg", prelude + " " + body)
    angle = float(angle_match.group(1)) if angle_match else 0.0
    cx, cy = gradient_center(style)
    args.extend([f"gradientMode = 3", f"gradientAngle = {angle:.1f}",
                 f"gradientCenterX = {cx:.4f}", f"gradientCenterY = {cy:.4f}"])
    return args


def repeating_gradient_args(style: Style, value: str, width: float | None = None,
                            height: float | None = None) -> list[str] | None:
    """Native args for one repeating linear, circle-radial or conic gradient.

    The engine repeats one period of at most four colour slots. The period is measured in CSS px
    along the gradient line or ray, or in degrees around a conic gradient, and it starts at zero.
    Every stop needs an explicit position in those units. Anything else returns None, and the
    rasterised path keeps it.
    """
    layers = paint_layers(value)
    if len(layers) != 1 or value.count("-gradient(") != 1:
        return None
    # A percentage radius makes an ellipse, and the engine keeps that radius in the slot the period uses.
    if percent_radius(style) is not None or slash_percent_radius(style)[0] is not None:
        return None
    kind, body = layers[0]
    if kind not in {"repeating-linear", "repeating-radial", "repeating-conic"}:
        return None
    prelude, stops = paint_stops(body, 1.0, extend=False)
    if not stops:
        return None
    # An ellipse repeats along its own radii, which the engine does not measure yet.
    if kind == "repeating-radial" and "circle" not in prelude.lower():
        return None
    stop_text = body[body.index(",") + 1:] if prelude and "," in body else body
    # Stop units must match the gradient: px for a line or ray, degrees for a conic.
    allowed = {"", "deg"} if kind == "repeating-conic" else {"", "px"}
    for number, unit in re.findall(r"(-?[0-9.]+)(%|px|deg)?",
                                   re.sub(r"#[0-9a-fA-F]{3,8}|(?:rgba?|hsla?)\([^)]*\)", "", stop_text)):
        try:
            zero = float(number) == 0.0
        except ValueError:
            return None
        if unit not in allowed or (unit == "" and not zero):
            return None
    for token in paint_split(stop_text):
        match = re.match(r"\s*(?:#[0-9a-fA-F]{3,8}|(?:rgba?|hsla?)\([^)]*\)|"
                         r"\b(?:white|black|red|blue|green|gray|grey|transparent)\b)(.*)", token, re.I)
        if match is None or not re.search(r"\d", match.group(1)):
            return None
    points = []
    for color, start, end in stops:
        points.append((color, start))
        if end > start + 1e-9:
            points.append((color, end))
    if not 2 <= len(points) <= 4 or abs(points[0][1]) > 1e-9 or points[-1][1] <= 1e-9:
        return None
    period = points[-1][1]
    positions = [position / period for _color, position in points]
    if any(positions[index] > positions[index + 1] + 1e-9 for index in range(len(positions) - 1)):
        return None
    if len(points) == 3 and not 0.0 < positions[1] < 1.0:
        return None
    if len(points) == 4 and not 0.0 < positions[1] <= positions[2] < 1.0:
        return None

    def pack(color) -> int:
        return ((int(color[0]) << 24) | (int(color[1]) << 16) | (int(color[2]) << 8) |
                int(round(color[3] * 255.0)))

    colours = [pack(color) for color, _position in points]
    # The engine reads a zero colour slot as unset, which would drop the stop that slot holds.
    if len(points) >= 3 and any(colour == 0 for colour in colours[1:-1]):
        return None
    if len(points) == 2:
        slot_args = [f"gradientA = 0x{colours[0]:08X}", f"gradientB = 0x{colours[1]:08X}"]
    else:
        second_position = positions[2] if len(points) == 4 else 1.0
        slot_args = [f"gradientA = 0x{colours[0]:08X}", f"gradientB = 0x{colours[-1]:08X}",
                     f"gradientC = 0x{colours[1]:08X}", f"gradientD = 0x{colours[2]:08X}",
                     f"gradientCPos = {positions[1]:.4f}", f"gradientDPos = {second_position:.4f}"]
    centre_x, centre_y = paint_centre(prelude)
    if kind == "repeating-linear":
        mode, angle, repeat = 1, gradient_angle(prelude, width, height) % 360.0, period
    elif kind == "repeating-radial":
        mode, angle, repeat = 2, 0.0, period
    else:
        from_match = re.search(r"from\s+(-?[0-9.]+)deg", prelude)
        mode = 3
        angle = float(from_match.group(1)) if from_match else 0.0
        repeat = period * 360.0
    return slot_args + [f"gradientCenterX = {centre_x:.4f}", f"gradientCenterY = {centre_y:.4f}",
                        f"gradientMode = {mode}", f"gradientAngle = {angle:.1f}",
                        f"gradientRepeat = {repeat:.4f}"]


def gradient_layer_args(style: Style, layer: str) -> list[str] | None:
    layer_style = Style()
    layer_style.values = dict(style.values)
    layer_style.values["background-image"] = layer
    layer_style.values["background"] = layer
    multi = gradient_multi(layer_style)
    if multi is not None:
        return multi_args(multi)
    simple = gradient(layer_style)
    if simple is None:
        return None
    args = [f"gradientA = 0x{simple[0]:08X}", f"gradientB = 0x{simple[1]:08X}",
            f"gradientMode = {simple[2]}", f"gradientAngle = {simple[3]:.1f}"]
    if simple[2] == 2:
        cx, cy = gradient_center(style)
        args.extend([f"gradientCenterX = {cx:.4f}", f"gradientCenterY = {cy:.4f}"])
    return args


def gradient_layer_multi(style: Style, layer: str) -> dict | None:
    layer_style = Style()
    layer_style.values = dict(style.values)
    layer_style.values["background-image"] = layer
    layer_style.values["background"] = layer
    return gradient_multi(layer_style)


def multi_args(multi: dict) -> list[str]:
    angle = multi["angle"] % 360.0
    return [f"gradientA = 0x{multi['a']:08X}", f"gradientB = 0x{multi['b']:08X}",
            f"gradientC = 0x{multi['c']:08X}", f"gradientD = 0x{multi['d']:08X}",
            f"gradientCPos = {multi['cp']:.4f}", f"gradientDPos = {multi['dp']:.4f}",
            f"gradientCenterX = {multi['cx']:.4f}", f"gradientCenterY = {multi['cy']:.4f}",
            f"gradientMode = {multi['mode']}", f"gradientAngle = {angle:.1f}"]


def gradient(style: Style) -> tuple[int, int, int, float] | None:
    value = style.get("background-image") or style.get("background") or ""
    if "gradient" not in value:
        return None
    layers = []
    index = 0
    while True:
        start = value.find("gradient(", index)
        if start < 0:
            break
        open_at = start + len("gradient")
        depth = 0
        end = -1
        for at in range(open_at, len(value)):
            if value[at] == "(":
                depth += 1
            elif value[at] == ")":
                depth -= 1
                if depth == 0:
                    end = at + 1
                    break
        if end < 0:
            break
        prefix_start = start
        while prefix_start > 0 and (value[prefix_start - 1].isalnum() or value[prefix_start - 1] in "-_"):
            prefix_start -= 1
        layer = value[prefix_start:end]
        mode = 2 if "radial-gradient" in layer else 1
        colors = []
        for token in re.findall(r"(#[0-9a-fA-F]{3,8}|(?:rgba?|hsla?)\([^)]*\)|\b(?:white|black|red|blue|green|gray|grey|transparent)\b)", layer):
            parsed = parse_color(token)
            if parsed is not None:
                colors.append(parsed)
        layers.append((colors, mode, gradient_angle(layer)))
        index = end
    if not layers:
        return None
    base = layers[-1]
    colors, mode, angle = base
    if len(colors) < 2:
        for candidate in reversed(layers[:-1]):
            if len(candidate[0]) >= 2:
                colors, mode, angle = candidate
                break
    if len(colors) < 2:
        return None
    if len(colors) >= 3:
        return colors[len(colors) // 2], colors[-1], mode, angle
    return colors[0], colors[-1], mode, angle



def transition_covers(style, properties):
    text = " ".join([style.get("transition", ""), style.get("transition-property", "")]).lower()
    for part in text.split(","):
        tokens = [token for token in part.replace("(", " ").replace(")", " ").split() if token]
        for token in tokens[:1]:
            if token == "all" or token in properties:
                return True
    return False

# Each category maps to one engine transition gate. Layout moves box sizes and padding or margin,
# transform moves rotation, scale and translation, and basis moves flex-basis.
LAYOUT_TRANSITION_PROPERTIES = (
    "width", "height", "min-width", "max-width", "min-height", "max-height",
    "padding", "padding-top", "padding-right", "padding-bottom", "padding-left",
    "margin", "margin-top", "margin-right", "margin-bottom", "margin-left",
)
TRANSFORM_TRANSITION_PROPERTIES = ("transform", "translate", "rotate", "scale")
BASIS_TRANSITION_PROPERTIES = ("flex-basis", "flex")

def transition_covers_fill(style):
    return transition_covers(style, ("background", "background-color", "fill"))

def text_length(value: str, font_size: float) -> float | None:
    text = value.strip().lower()
    if not text:
        return None
    try:
        if text.endswith("rem"):
            return float(text[:-3]) * 16.0
        if text.endswith("em"):
            return float(text[:-2]) * font_size
    except ValueError:
        return None
    return parse_length(text)


def transition_timing(style: Style) -> tuple[float, float, int, tuple[float, float, float, float] | None,
                                            tuple[int, int] | None] | None:
    value = style.get("transition", "").strip()
    if not value:
        parts = []
        for name in ("transition-property", "transition-duration", "transition-delay", "transition-timing-function"):
            if style.get(name):
                parts.append(f"{name}: {style.get(name)}")
        value = "; ".join(parts)
    if not value:
        return None
    chunks = [chunk.strip() for chunk in _split_top_level(value) if chunk.strip()]
    picked = None
    relevant = ("background", "opacity", "border-radius", "padding", "width",
                "height", "transform", "box-shadow", "color", "all")
    for chunk in chunks:
        if any(name in chunk for name in relevant):
            picked = chunk
            break
    if picked is None:
        picked = chunks[0]
    times = re.findall(r"([0-9.]+)(ms|s)\b", picked)
    if not times:
        return None
    duration = float(times[0][0]) * (1.0 if times[0][1] == "ms" else 1000.0)
    delay = 0.0
    if len(times) > 1:
        delay = float(times[1][0]) * (1.0 if times[1][1] == "ms" else 1000.0)
    easing = 4
    if "linear" in picked:
        easing = 0
    elif "ease-in-out" in picked:
        easing = 7
    elif "ease-in" in picked:
        easing = 5
    elif "ease-out" in picked:
        easing = 6
    elif "ease" in picked:
        easing = 4
    duration_value = style.get("transition-duration", "").strip()
    if duration_value:
        match = re.match(r"([0-9.]+)(ms|s)\b", duration_value)
        if match:
            duration = float(match.group(1)) * (1.0 if match.group(2) == "ms" else 1000.0)
    delay_value = style.get("transition-delay", "").strip()
    if delay_value:
        match = re.match(r"(-?[0-9.]+)(ms|s)\b", delay_value)
        if match:
            delay = float(match.group(1)) * (1.0 if match.group(2) == "ms" else 1000.0)
    timing_value = style.get("transition-timing-function", "").strip()
    if timing_value:
        easing = {"linear": 0, "ease": 4, "ease-out": 6, "ease-in": 5,
                  "ease-in-out": 7}.get(timing_value, easing)
    bezier = None
    steps = None
    for source in (timing_value, picked):
        match = re.search(r"cubic-bezier\(([^)]+)\)", source)
        if match:
            try:
                values = tuple(float(part.strip()) for part in match.group(1).split(","))
            except ValueError:
                values = ()
            if len(values) == 4:
                bezier = values
                easing = 8
                break
        step_match = re.search(r"steps\(([^)]+)\)", source)
        if step_match:
            fields = [field.strip() for field in step_match.group(1).split(",") if field.strip()]
            try:
                count = int(float(fields[0]))
            except (ValueError, IndexError):
                count = 0
            direction = fields[1].lower() if len(fields) > 1 else "jump-end"
            jump = {"jump-end": 0, "end": 0, "jump-start": 1, "start": 1,
                    "jump-none": 2, "jump-both": 3}.get(direction, 0)
            if count > 0:
                steps = (count, jump)
                easing = 9
                break
        if "step-start" in source:
            steps = (1, 1)
            easing = 9
            break
        if "step-end" in source:
            steps = (1, 0)
            easing = 9
            break
    return duration, delay, easing, bezier, steps


def shadow_layers(style: Style) -> list[tuple[int, float, float, float, float, bool]]:
    value = style.get("box-shadow", "")
    if not value or value == "none":
        return []
    layers = []
    for layer in split_selector_list(value):
        inset = bool(re.search(r"\binset\b", layer))
        clean = re.sub(r"\binset\b", " ", layer)
        colors = re.findall(r"(#[0-9a-fA-F]{3,8}|(?:rgba?|hsla?)\([^)]*\))", clean)
        color = parse_color(colors[-1]) if colors else 0x00000066
        clean = re.sub(r"(#[0-9a-fA-F]{3,8}|(?:rgba?|hsla?)\([^)]*\))", " ", clean)
        lengths = [float(token[:-2] if token.endswith("px") else token)
                   for token in clean.split() if token == "0" or re.fullmatch(r"-?(?:\d+(?:\.\d*)?|\.\d+)px", token)]
        if len(lengths) < 2:
            continue
        layers.append((color if color is not None else 0x00000066,
                       lengths[0], lengths[1], lengths[2] if len(lengths) > 2 else 0.0,
                       lengths[3] if len(lengths) > 3 else 0.0, inset))
    return layers


def shadow(style: Style):
    layers = shadow_layers(style)
    return layers[0][:5] if layers else None


def border_side_color(style: Style, side: str) -> int:
    parsed = parse_color(style.get(f"border-{side}-color", ""))
    if parsed is not None:
        return parsed
    for token in style.get(f"border-{side}", "").split():
        parsed = parse_color(token)
        if parsed is not None:
            return parsed
    return 0


def border_side(style: Style, side: str) -> float:
    value = style.get(f"border-{side}", "")
    if value:
        token = value.split()[0]
        match = re.match(r"([0-9.]+)px", token)
        if match:
            return float(match.group(1))
    value = style.get(f"border-{side}-width", "")
    match = re.match(r"([0-9.]+)px", value)
    return float(match.group(1)) if match else 0.0


def default_side_color(style: Style, fallback: int) -> int:
    """Colour shared by the border sides that do not set their own colour."""
    for side in ("top", "right", "bottom", "left"):
        color = border_side_color(style, side)
        if color:
            return color
    return fallback


def border(style: Style, unsupported: list[tuple[str, int, str, str, str]], file: str, line: int) -> tuple[float, int]:
    width = 0.0
    color = 0
    value = style.get("border", "")
    if value:
        parts = value.split()
        for part in parts:
            parsed = parse_color(part)
            if parsed is not None:
                color = parsed
            length = parse_length(part)
            if length is not None:
                width = length
    width = first_length(style, "border-width") or width
    color_value = style.get("border-color")
    if color_value:
        parsed = parse_color(color_value)
        if parsed is not None:
            color = parsed
    return width, color


def text_color(style: Style) -> int | None:
    value = style.get("color")
    return parse_color(value) if value else None


TEXT_DECORATION_LINES = ("underline", "overline", "line-through", "blink")
TEXT_DECORATION_STYLES = ("solid", "double", "dotted", "dashed", "wavy")


def expand_text_decoration(value: str) -> dict[str, str] | None:
    """Expand the `text-decoration` shorthand into its four longhands.

    CSS Text Decoration 3 accepts the line, style, colour and thickness
    components in any order and resets the omitted ones to their initial
    values. Returning None marks an invalid declaration; the caller reports it
    and leaves the previous cascade untouched.
    """
    tokens = _split_ws_top_level(value.strip())
    if not tokens:
        return None
    if len(tokens) == 1 and tokens[0].lower() == "none":
        return {"text-decoration-line": "none", "text-decoration-style": "solid",
                "text-decoration-color": "currentcolor",
                "text-decoration-thickness": "auto"}
    lines: list[str] = []
    style: str | None = None
    color: str | None = None
    thickness: str | None = None
    for token in tokens:
        lower = token.lower()
        if lower in TEXT_DECORATION_LINES:
            if "none" in lines:
                return None
            if lower not in lines:
                lines.append(lower)
        elif lower in TEXT_DECORATION_STYLES:
            if style is not None:
                return None
            style = lower
        elif lower in {"auto", "from-font"}:
            if thickness is not None:
                return None
            thickness = lower
        elif parse_color(token) is not None or lower == "currentcolor":
            if color is not None:
                return None
            color = lower
        elif parse_length(token) is not None or lower.endswith("%"):
            if thickness is not None:
                return None
            thickness = lower
        else:
            return None
    return {"text-decoration-line": " ".join(lines) if lines else "none",
            "text-decoration-style": style or "solid",
            "text-decoration-color": color or "currentcolor",
            "text-decoration-thickness": thickness or "auto"}


def text_decoration_style_code(value: str) -> int | None:
    style = value.strip().lower()
    if style in {"", "solid"}:
        return 0
    return {"dotted": 1, "dashed": 2, "double": 3, "wavy": 4}.get(style)


def font_size(style: Style, default: float) -> float:
    value = first_length(style, "font-size")
    return value if value is not None else default


def flex_direction(style: Style, default: str = "row") -> str:
    value = style.get("flex-direction", "").strip()
    if not value:
        parts = style.get("flex-flow", "").split()
        if parts and parts[0] in {"row", "row-reverse", "column", "column-reverse"}:
            value = parts[0]
    return value or default


def flex_wrap_value(style: Style) -> str:
    value = style.get("flex-wrap", "").strip().lower()
    if not value:
        for part in style.get("flex-flow", "").split():
            if part in {"wrap", "wrap-reverse", "nowrap"}:
                return part
    return value


def intrinsic_content_height(element, rules, variables, width, unsupported,
                             viewport_width: int | None = None) -> float:
    media_width = viewport_width if viewport_width is not None else (width or 0)
    style = declared_style(element, rules, variables, media_width, unsupported, "style.css")
    children = [child for child in element.children if isinstance(child, Element)]
    if not children:
        return 0.0
    inner_width = first_length(style, "width") or width
    display = style.get("display", "")
    if display == "grid":
        columns = max(1, grid_column_count(style, inner_width))
        gap = gap_length(style, "column")
        used = 0
        row_height = 0.0
        totals: list[float] = []
        for child in children:
            child_style = declared_style(child, rules, variables, inner_width, unsupported, "style.css")
            span_match = re.search(r"span\s+([0-9]+)", child_style.get("grid-column", ""))
            span = max(1, min(columns, int(span_match.group(1)))) if span_match else 1
            if used + span > columns:
                totals.append(row_height)
                used, row_height = 0, 0.0
            height = first_length(child_style, "height") or 0.0
            row_height = max(row_height, height)
            used += span
        totals.append(row_height)
        return sum(totals) + gap * max(0, len(totals) - 1)
    if display == "flex" and flex_wrap_value(style) == "wrap":
        column_gap = gap_length(style, "row")
        row_gap = gap_length(style, "column")
        used = 0.0
        row_height = 0.0
        totals: list[float] = []
        for child in children:
            child_style = declared_style(child, rules, variables, inner_width, unsupported, "style.css")
            child_width = first_length(child_style, "width") or 0.0
            child_height = first_length(child_style, "height") or 0.0
            if used > 0 and used + child_width > inner_width:
                totals.append(row_height)
                used, row_height = 0.0, 0.0
            used += child_width + column_gap
            row_height = max(row_height, child_height)
        totals.append(row_height)
        return sum(totals) + row_gap * max(0, len(totals) - 1)
    return 0.0


FLEX_KEYWORDS: dict[str, tuple[float, float, str]] = {
    "none": (0.0, 0.0, "auto"),
    "auto": (1.0, 1.0, "auto"),
    "initial": (0.0, 1.0, "auto"),
}


def flex_shorthand_values(value: str) -> tuple[float | None, float | None, str | None]:
    """Expand the CSS `flex` shorthand into grow, shrink and basis.

    `None` means the shorthand does not supply that component. The basis stays
    as its raw token ("auto", a length, a percentage or a calc); implicit
    zero-basis forms use "0%" so callers resolve them like an explicit 0%.
    """
    tokens = split_function_args(value)
    if not tokens:
        return None, None, None
    keyword = tokens[0].lower()
    if len(tokens) == 1 and keyword in FLEX_KEYWORDS:
        return FLEX_KEYWORDS[keyword]

    def number(token: str) -> float | None:
        try:
            return float(token)
        except ValueError:
            return None

    grow = number(tokens[0])
    if grow is None:
        # A lone non-number is a basis, so flex: <basis>.
        if len(tokens) == 1:
            return 1.0, 1.0, tokens[0]
        return None, None, None
    if len(tokens) == 1:
        return grow, 1.0, "0%"
    shrink = number(tokens[1])
    if len(tokens) == 2:
        if shrink is not None:
            return grow, shrink, "0%"
        # A lone number followed by a length is a basis, so flex: <grow> <basis>.
        return grow, 1.0, tokens[1]
    if shrink is None:
        return None, None, None
    return grow, shrink, tokens[2]


def flex_components(style: Style) -> tuple[float, float, str | None]:
    """Resolve flex longhands over the shorthand, applying CSS initial values."""
    grow, shrink, basis = flex_shorthand_values(style.get("flex", ""))
    longhand = style.get("flex-grow", "").strip()
    if longhand:
        try:
            grow = float(longhand)
        except ValueError:
            pass
    longhand = style.get("flex-shrink", "").strip()
    if longhand:
        try:
            shrink = float(longhand)
        except ValueError:
            pass
    longhand = style.get("flex-basis", "").strip()
    if longhand:
        basis = longhand
    return (max(0.0, grow) if grow is not None else 0.0,
            max(0.0, shrink) if shrink is not None else 1.0,
            basis)


def flex_shrink(style: Style) -> float:
    return flex_components(style)[1]


def flex_basis_value(style: Style, element: Element, rules: list[Rule],
                     variables: dict[str, str], viewport_width: int,
                     unsupported: list[tuple[str, int, str, str, str]],
                     available: float | None,
                     available_height: float | None) -> float | None:
    """Resolve a flex-basis token to pixels, with None for the auto basis.

    Percentage and calc bases resolve against the parent's main axis when the
    containing block size is known; the parent's declared size is the fallback.
    """
    _, _, basis_raw = flex_components(style)
    # Zero percent is zero whatever the parent size, so it resolves without a
    # containing block and is emitted as an explicit basis value.
    basis = 0.0 if basis_raw == "0%" else None
    if basis is None and basis_raw and basis_raw != "auto":
        basis = parse_length(basis_raw)
    if basis is None and basis_raw and basis_raw != "auto":
        basis = parse_length(basis_raw, available)
    if basis is None and basis_raw and (basis_raw.endswith("%") or "calc(" in basis_raw):
        basis_parent = available
        if isinstance(element.parent, Element):
            basis_parent_style = declared_style(element.parent, rules, variables, viewport_width,
                                                unsupported, "style.css")
            parent_axis = flex_direction(basis_parent_style)
            if parent_axis == "column":
                basis_parent = available_height
            if basis_parent is None:
                parent_size = first_length(basis_parent_style, "height" if parent_axis == "column" else "width")
                if parent_size is not None:
                    if uses_content_box(element.parent.tag, basis_parent_style):
                        basis_parent = parent_size
                    else:
                        p_top, p_right, p_bottom, p_left = padding_edges(basis_parent_style)
                        p_border = border(basis_parent_style, unsupported, "style.css",
                                          element.parent.line)[0] or 0.0
                        if parent_axis == "column":
                            basis_parent = max(parent_size - p_top - p_bottom - p_border * 2.0, 0.0)
                        else:
                            basis_parent = max(parent_size - p_left - p_right - p_border * 2.0, 0.0)
        if basis_parent:
            basis = parse_length(basis_raw, basis_parent)
            if basis is None and basis_raw.endswith("%"):
                try:
                    basis = basis_parent * float(basis_raw[:-1]) / 100.0
                except ValueError:
                    basis = None
    return basis


WHITE_SPACE = {"normal": 1, "nowrap": 2, "pre": 3, "pre-wrap": 4, "pre-line": 5, "break-spaces": 6}


def direct_text(element: Element, preserve: bool = False) -> str:
    pieces: list[str] = []
    for child in element.children:
        if isinstance(child, str):
            pieces.append(child)
        elif child.tag in INLINE_TEXT or (child.tag == "a" and (
                element.tag in TEXT_RUN_TAGS or element.tag in INLINE_TEXT)):
            pieces.append(direct_text(child, True))
    text = "".join(pieces)
    return text if preserve else re.sub(r"[ \t\r\n\f]+", " ", text).strip(" ")


def own_text(element: Element, preserve: bool = False) -> str:
    pieces = [child for child in element.children if isinstance(child, str)]
    text = "".join(pieces)
    return text if preserve else re.sub(r"[ \t\r\n\f]+", " ", text).strip(" ")


# A text run is a stretch of text with its own inline style, drawn by one textSpan. The engine gives
# each character to the first span that covers it, so the runs of one text never overlap: the
# converter walks the inline tree into pieces, then groups the characters that share a style.
LINK_COLOR = "#0000EE"
MARK_COLOR = "#000000"
MARK_BACKGROUND = "#FFFF00"
ITALIC_TAGS = {"em", "i", "cite", "dfn", "var"}
UNDERLINE_TAGS = {"u", "ins"}
STRIKE_TAGS = {"s", "del", "strike"}
MONO_TAGS = {"code", "kbd", "samp", "tt"}
QUOTES = (("“", "”"), ("‘", "’"))
# Inline containers whose text a run keeps. Replaced and form elements are reported and left out,
# since a run draws only text.
RUN_CONTAINERS = INLINE_TEXT | {"a", "time", "data", "label", "output", "font", "big", "tt", "acronym", "strike"}
RUN_DROPPED_TAGS = {"img", "svg", "input", "button", "select", "textarea", "video", "audio",
                    "canvas", "iframe", "object", "embed", "picture", "meter", "progress"}
COLLAPSIBLE = " \t\n\r\f"
RUN_SPAN_CAP = 64  # KUI_TEXT_SPAN_CAP in engine/include/kui/kui.h
SPAN_FLAG_NAMES = ((1, "SPAN_ITALIC"), (2, "SPAN_UNDERLINE"), (4, "SPAN_STRIKE"))


@dataclass(frozen=True)
class RunFace:
    """The text state of a run. An inline child takes it from the run around it."""
    weight: int
    italic: bool
    underline: bool
    strike: bool
    color: int | None
    family: int
    size: float
    shift: float
    transform: str
    # The colour the run takes under :hover and :active, or None to keep its own colour.
    hover: int | None = None
    active: int | None = None


@dataclass(frozen=True)
class RunBox:
    """The inline box a run sits in. Its background paints every run inside it. Its border, radius
    and padding are drawn at the first and last run, where a browser draws the ends of the box. Its
    margins move the text beside it: the left margin before the first run, the right one after the
    last. A run carries the margins of the boxes that start or end at it."""
    background: int = 0
    message: int = 0
    border: float = 0.0
    border_color: int = 0
    radius: float = 0.0
    pad_x: float = 0.0
    pad_y: float = 0.0
    margin_left: float = 0.0
    margin_right: float = 0.0

    @property
    def decorated(self) -> bool:
        """True when the box draws a border, radius or padding around its text."""
        return bool(self.border or self.radius or self.pad_x or self.pad_y)


@dataclass(frozen=True)
class RunStyle:
    """What one textSpan changes about the node's own text. The default changes nothing."""
    weight: int = 0
    flags: int = 0
    color: int = 0
    background: int = 0
    family: int = -1
    size: float = 0.0
    shift: float = 0.0
    pad_x: float = 0.0
    pad_y: float = 0.0
    border: float = 0.0
    border_color: int = 0
    radius: float = 0.0
    message: int = 0
    hover_color: int = 0
    active_color: int = 0
    margin_left: float = 0.0
    margin_right: float = 0.0


PLAIN_RUN = RunStyle()


@dataclass
class RunPiece:
    """A stretch of source text, or a line break, with the style it is drawn in."""
    text: str
    face: RunFace
    box: RunBox
    hard: bool = False


def bolder_weight(parent: int) -> int:
    """The weight that CSS `bolder` gives a child of a text with the parent weight."""
    return 400 if parent < 350 else 700 if parent < 550 else 900


def numeric_weight(value: str, default: int) -> int:
    try:
        return int(round(float(value)))
    except ValueError:
        return default


def apply_text_transform(value: str, transform: str) -> str:
    if transform == "uppercase":
        return value.upper()
    if transform == "lowercase":
        return value.lower()
    if transform == "capitalize":
        return " ".join(word[:1].upper() + word[1:] for word in value.split(" "))
    return value


def italic_of(style: Style) -> bool:
    font_text = (style.get("font-style", "") + " " + style.get("font", "")).lower()
    return "italic" in font_text or "oblique" in font_text


def has_decoration(style: Style, line: str) -> bool:
    return line in set(style.get("text-decoration-line", "").strip().lower().split())


def quote_level(element: Element) -> int:
    """How many q elements enclose this one: browsers alternate the quote marks at each level."""
    level = 0
    parent = element.parent
    while parent is not None:
        if parent.tag == "q":
            level += 1
        parent = parent.parent
    return level


def run_style(face: RunFace, box: RunBox, base: RunFace, problems: set[str]) -> RunStyle:
    """The textSpan that draws a run, relative to the node's own style. A property the span cannot
    undo (italic under a node that is italic) is recorded in problems instead."""
    flags = 0
    if face.italic and not base.italic:
        flags |= 1
    elif base.italic and not face.italic:
        problems.add("font-style: normal inside italic text is not converted")
    if face.underline and not base.underline:
        flags |= 2
    if face.strike and not base.strike:
        flags |= 4
    color = face.color if face.color is not None and face.color != base.color else 0
    # A state colour equal to the run's own colour changes nothing, so the span carries none.
    hover_color = face.hover if face.hover is not None and face.hover != face.color else 0
    active_color = face.active if face.active is not None and face.active != face.color else 0
    return RunStyle(
        weight=face.weight if face.weight != base.weight else 0,
        flags=flags,
        color=color,
        background=box.background,
        family=face.family if face.family != base.family else -1,
        size=face.size if abs(face.size - base.size) > 0.01 else 0.0,
        shift=face.shift if abs(face.shift) > 0.01 else 0.0,
        pad_x=box.pad_x,
        pad_y=box.pad_y,
        border=box.border,
        border_color=box.border_color,
        radius=box.radius,
        message=box.message,
        hover_color=hover_color,
        active_color=active_color,
        margin_left=box.margin_left,
        margin_right=box.margin_right,
    )


MARGIN_LOST = "a margin on collapsed whitespace or an empty inline box is not drawn"


def lose_margin(line: list[tuple[str, RunFace, RunBox]], box: RunBox, problems: set[str]) -> None:
    """Checks a character that trimming just took off a line. The characters of one run share its box,
    so the run's margin still draws while one of them stays on the line."""
    if (box.margin_left or box.margin_right) and not any(other is box for _, _, other in line):
        problems.add(MARGIN_LOST)


def run_lines(pieces: list[RunPiece], base: RunFace, preserve: bool, split: bool,
              problems: set[str]) -> list[tuple[str, list[tuple[int, int, RunStyle]]]]:
    """The lines of a run list, each with the byte spans that style it.

    Whitespace collapses as in a browser unless the text is preformatted. A line break starts a new
    line when split is set; otherwise it stays a newline inside the line. Characters that share a
    RunStyle share one span, so the spans never overlap."""
    lines: list[list[tuple[str, RunFace, RunBox]]] = [[]]
    for piece in pieces:
        if piece.hard:
            if split:
                lines.append([])
                if piece.box.margin_left or piece.box.margin_right:
                    problems.add(MARGIN_LOST)
            else:
                lines[-1].append(("\n", piece.face, piece.box))
            continue
        line = lines[-1]
        before = len(line)
        for ch in apply_text_transform(piece.text, piece.face.transform):
            if not preserve and ch in COLLAPSIBLE:
                if not line or line[-1][0] in COLLAPSIBLE:
                    continue
                ch = " "
            line.append((ch, piece.face, piece.box))
        if len(line) == before and (piece.box.margin_left or piece.box.margin_right):
            problems.add(MARGIN_LOST)
    if not preserve or split:
        for line in lines:
            while line and line[0][0] in COLLAPSIBLE:
                lose_margin(line, line.pop(0)[2], problems)
            while line and line[-1][0] in COLLAPSIBLE:
                lose_margin(line, line.pop()[2], problems)
    kept = [line for line in lines if line or not split] or [[]]
    out: list[tuple[str, list[tuple[int, int, RunStyle]]]] = []
    for line in kept:
        chars: list[str] = []
        spans: list[list] = []
        offset = 0
        styles: dict[tuple[RunFace, RunBox], RunStyle] = {}
        for ch, face, box in line:
            width = len(ch.encode("utf-8"))
            chars.append(ch)
            run = styles.get((face, box))
            if run is None:
                run = run_style(face, box, base, problems)
                styles[(face, box)] = run
            if run != PLAIN_RUN:
                if spans and spans[-1][1] == offset and spans[-1][2] == run:
                    spans[-1][1] = offset + width
                else:
                    spans.append([offset, offset + width, run])
            offset += width
        out.append(("".join(chars), [(start, end, run) for start, end, run in spans]))
    return out


def line_height_ratio(value: str, size: float) -> float | None:
    match = re.fullmatch(r"([0-9]+(?:\.[0-9]+)?|\.[0-9]+)(px|em|rem|%)?", value.strip())
    if match is None or size <= 0:
        return None
    number = float(match.group(1))
    if number <= 0:
        return None
    unit = match.group(2)
    if unit == "px": return number / size
    if unit == "rem": return number * 16.0 / size
    if unit == "%": return number / 100.0
    return number


# Controls and images that sit inside a line of text. A text block that holds one lays its text and these
# controls out as one wrapping row, in document order, rather than stacking them.
ATOMIC_INLINE_TAGS = {"input", "select", "textarea", "button", "img"}
# Boxes that sit in a line of text as one piece, as a control does. Each keeps its own width and height,
# and the line wraps around it, as an inline-block does in a browser. Which elements these are depends on
# the cascade, so Converter.is_flow_atom reads the display.
ATOMIC_INLINE_DISPLAYS = {"inline-block", "inline-flex", "inline-grid", "inline-table"}
# Displays whose layout places their children itself, so a block with these keeps that layout.
LAYOUT_DISPLAYS = {"flex", "inline-flex", "grid", "inline-grid", "table", "inline-table"}


def has_block_children(element: Element) -> bool:
    return any(isinstance(child, Element) and child.tag not in INLINE_TEXT for child in element.children)


def inline_only(element: Element) -> bool:
    """True when every node under the element is text, an inline text tag, a link or a line break."""
    for child in element.children:
        if isinstance(child, str):
            continue
        if child.tag not in INLINE_TEXT and child.tag not in {"a", "br"}:
            return False
        if not inline_only(child):
            return False
    return True


@dataclass
class InlineRun:
    """Inline content between two block children. It lays out as one anonymous block, in place."""

    items: list


def split_at_breaks(items: list) -> list[list]:
    """The lines of inline content: each br ends one line. Content after the last br is a line only when
    it holds something, so a trailing br does not start an empty line."""
    lines: list[list] = [[]]
    for item in items:
        if isinstance(item, Element) and item.tag == "br":
            lines.append([])
        else:
            lines[-1].append(item)
    if all(isinstance(item, str) and not item.strip(COLLAPSIBLE)
           or isinstance(item, Element) and item.tag in {"script", "style"} for item in lines[-1]):
        lines.pop()
    return lines


def avatar_status(element: Element, key: str, width: float, height: float,
                  radius: float, text_expr: str) -> str:
    classes = element.classes()
    if "online" in classes:
        color = 0x23A55AFF
    elif "idle" in classes:
        color = 0xF0B232FF
    else:
        return text_expr
    dot = (f'box(key = "{key}-status", width = 8.0, height = 8.0, radius = 4.0, '
           f'fillColor = 0x{color:08X}, borderWidth = 2.0, borderColor = 0x2B2D31FF, '
           f'position = 1, right = -3.0, bottom = -3.0)')
    return (f'box(key = "{key}-wrap", width = {width:.1f}, height = {height:.1f}, '
            f'radius = {radius:.1f}, children = [{text_expr}, {dot}])')


@dataclass(frozen=True)
class ScrollPlumbing:
    """The generated pieces that carry scroll offsets into a page.

    Each field includes its own line breaks. A page without a scroll container gets empty
    fields, so its generated code has no scroll import, offsets, clamp or wheel handler.
    """

    imports: str
    state: str
    view_param: str
    view_arg: str
    keys: str
    clamp: str
    wheel: str


class Converter:
    def __init__(self, source: Path, out: Path, width: int, height: int,
                 live: bool = False, html_file: str = "index.html",
                 color_scheme: str = "light", app_name: str | None = None,
                 fluid: bool = False) -> None:
        if color_scheme not in {"light", "dark"}:
            raise ValueError("color_scheme must be 'light' or 'dark'")
        self.color_scheme = color_scheme
        # fluid: the window owns the viewport. The app opens resizable, and the
        # root and the viewport-sized boxes read the live window size.
        self.fluid = fluid
        self.app_name = app_name or source.name
        self.source = source
        self.html_file = html_file
        self.live = live
        self.live_messages: list[tuple[int, str]] = []
        self.live_inputs: list[tuple[str, str]] = []
        self.live_styles: dict[str, Style] = {}
        self.live_next_message = 1000
        # Mutable state of the form controls: variable name -> (Kestrel type, initial value). The
        # variables are declared at the top of the generated file and passed to view(); see form_state.
        self.form_states: dict[str, tuple[str, str]] = {}
        self.form_index: dict[str, int] = {}
        # (message, Kestrel statement) for each control click, and the message of each control part.
        self.form_actions: list[tuple[int, str]] = []
        # One statement per state variable that runs on every event, as a range input's binding does.
        self.form_events: dict[str, str] = {}
        self.form_messages: dict[tuple[str, int], int] = {}
        # Elements whose code is written before they are emitted, keyed by id(element); see emit_details.
        # The element is kept in the value so its id stays unique for the whole conversion.
        self.pre_emitted: dict[int, tuple[Element, str]] = {}
        self.radio_groups: dict[str, list[Element]] | None = None
        # (message, kind, target, line) for each link that sends a click message; see link_message.
        self.link_actions: list[tuple[int, str, str, int]] = []
        self.id_elements: set[str] = set()
        self.out = out
        self.width = width
        self.height = height
        self.counter = 0
        self.unsupported: list[tuple[str, int, str, str, str]] = []
        # text-shadow declarations, keyed by the rule that gave them. A text node that takes a
        # shadow marks its rule, and the report names the rules that no text node took.
        self.pending_text_shadows: list[tuple[str, int, str]] = []
        self.carried_text_shadows: set[tuple[str, int]] = set()
        self.approximations: list[tuple[str, int, str, str, str]] = []
        # Transcoded PNG -> the note its color step produced; a copy is written once (see transcode_image).
        self.transcode_notes: dict[Path, str | None] = {}
        # Engine-readable image -> whether a browser would transform its pixels (see needs_transcode).
        self.metadata_transcodes: dict[Path, bool] = {}
        self.layout_heights: dict[int, float | None] = {}
        self.layout_widths: dict[int, float | None] = {}
        self.tags: set[str] = set()
        self.properties: set[str] = set()
        self.key_counter = 0
        self.node_map: list[dict] = []
        self.scroll_keys: list[str] = []
        self.key_cache: dict[int, str] = {}
        self.keyframes: dict[str, Keyframes] = {}
        self.element_lines: dict[str, int] = {}
        self.text_state_cache: dict[tuple[str, int], tuple[int | None, Element | None]] = {}
        # Ancestor filters in application order (nearest first).  Emitted
        # colour literals are transformed per element; this stack is for
        # generated assets (SVG and painted gradients), which are written
        # outside the .kes expression tree.
        self.filter_chain: list[FilterOp] = []
        # Filtered raster copies, keyed by (source path, composed chain).
        # Several elements can share one asset and one filter; they reuse one
        # generated PNG for the whole conversion.
        self.filtered_rasters: dict[tuple[str, tuple[FilterOp, ...]], Path] = {}
        self.node_styles: dict[int, Style] = {}

    def key(self, element: Element) -> str:
        cached = self.key_cache.get(id(element))
        if cached is not None:
            self.element_lines[cached] = element.line
            return cached
        ident = element.attr("id")
        if ident:
            self.id_elements.add(ident)
        if not ident:
            self.key_counter += 1
            ident = f"{element.tag}-{self.key_counter}"
        parts = []
        current = element
        while current is not None and current.tag != "document":
            ordinal = 1
            if current.parent:
                for sibling in current.parent.children:
                    if sibling is current: break
                    if isinstance(sibling, Element) and sibling.tag == current.tag: ordinal += 1
            parts.append(f"{current.tag}:nth-of-type({ordinal})")
            if current.tag == "body": break
            current = current.parent
        self.node_map.append({"key": ident, "selector": " > ".join(reversed(parts)),
                              "tag": element.tag, "line": element.line})
        self.element_lines[ident] = element.line
        self.key_cache[id(element)] = ident
        return ident

    def report_uncovered_state_transitions(self, element: Element, rules: list[Rule],
                                           variables: dict[str, str], style: Style) -> None:
        """Report a hover colour that the transition declares but the native state switches at once."""
        hover = state_style(element, rules, variables, ":hover", self.unsupported)
        for covered, names, label in (
                (("border-color", "border"), ("border-color", "border"), "hover border colour"),
                (("color",), ("color",), "hover text colour")):
            if not transition_covers(style, covered):
                continue
            for name in names:
                if name in hover.values:
                    line = hover.origins.get(name, ("style.css", element.line))[1]
                    entry = ("style.css", line, f"{name}: {hover.get(name)}",
                             f"{label} changes at once, the transition is not native", "approximated")
                    if entry not in self.unsupported:
                        self.unsupported.append(entry)
                    break

    def report_font_family(self, element: Element, style: Style) -> None:
        """Report a family list that neither a bundled face nor an @font-face file covers. The default
        Inter face draws its text instead."""
        family = style.get("font-family", "").strip()
        names = [raw.strip().strip("\"'").lower() for raw in family.split(",")]
        names = [name for name in names if name]
        if not names or names[0] in {"inherit", "initial", "unset"}:
            return
        if any(name in self.custom_faces or _font_family_name_index(name) is not None for name in names):
            return
        file, line = style.origins.get("font-family", ("style.css", element.line))
        entry = (file, line, f"font-family: {family}",
                 "the family is not one of the bundled faces, so the default Inter face is used", "approximated")
        if entry not in self.approximations:
            self.approximations.append(entry)

    def mark_state_scopes(self, root: Element, rules: list[Rule]) -> None:
        """Give each descendant :hover or :active target the key of the element it follows."""
        for pseudo, attr in ((":hover", "hover_scope"), (":active", "active_scope")):
            for element in iter_elements(root):
                matches = hover_scope_matches(element, rules, pseudo)
                if not matches:
                    continue
                scope_root = matches[0][0]
                setattr(element, attr, self.key(scope_root))
                setattr(scope_root, f"{attr}_root", True)

    def with_scope_key(self, code: str, key: str) -> str | None:
        """Name a scope root in its builder call unless the call already carries the key."""
        if f'key = "{key}"' in code:
            return code
        if not code.endswith(")"):
            return None
        return code[:-1] + f', key = "{key}")'

    def add_side_border_args(self, args: list[str], style: Style, default_color: int | None) -> None:
        """Emit each declared border side's width, and its colour when it differs from default_color."""
        labels = ("borderSideLeft", "borderSideTop", "borderSideRight", "borderSideBottom")
        color_labels = ("borderLeftColor", "borderTopColor", "borderRightColor", "borderBottomColor")
        for side, label, color_label in zip(("left", "top", "right", "bottom"), labels, color_labels):
            width = border_side(style, side)
            if not width:
                continue
            args.append(f"{label} = {width:.1f}")
            color = border_side_color(style, side)
            if color and color != default_color:
                args.append(f"{color_label} = {self.color_literal(color)}")

    def add_border_style(self, args: list[str], style: Style, outline: bool = True) -> None:
        if outline and not any(item.startswith("outlineWidth = ") for item in args):
            self.add_outline_style(args, style)
        if any(item.startswith("borderStyle = ") for item in args):
            return
        value = (style.get("border-style", "") + " " + style.get("border", "")).lower()
        if "dotted" in value:
            code = 1
        elif "dashed" in value:
            code = 2
        elif "double" in value:
            code = 3
        else:
            code = 0
        if code:
            args.append(f"borderStyle = {code}")
            self.note_border_approximation(style, code)
        for side, label in (("left", "Left"), ("top", "Top"), ("right", "Right"), ("bottom", "Bottom")):
            side_value = (style.get(f"border-{side}-style", "") + " " + style.get(f"border-{side}", "")).lower()
            side_style = 1 if "dotted" in side_value else 2 if "dashed" in side_value else 3 if "double" in side_value else 0
            if side_style:
                args.append(f"border{label}Style = {side_style}")
                self.note_border_approximation(style, side_style, side)

    def note_border_approximation(self, style: Style, code: int, side: str = "") -> None:
        """Dotted, dashed and double lines use the engine's own dash, dot and gap lengths, so each
        one is reported as approximated rather than passed through as an exact match."""
        label = {1: "dotted", 2: "dashed", 3: "double"}[code]
        names = [f"border-{side}-style", f"border-{side}"] if side else []
        names += ["border-style", "border"]
        origin, line = next((style.origins[name] for name in names if name in style.origins), ("style.css", 0))
        self.approximations.append((origin, line, f"border-style: {label}",
                                    "the engine draws this line style with its own dash and gap lengths",
                                    "approximated"))

    def add_outline_style(self, args: list[str], style: Style) -> None:
        outline_value = style.get("outline", "").strip().lower()
        outline_width = outline_width_of(style)
        if outline_width > 0:
            args.append(f"outlineWidth = {outline_width:.2f}")
            color_match = re.search(r"#[0-9a-fA-F]{3,8}|rgba?\([^)]*\)|hsla?\([^)]*\)", outline_value)
            outline_color = parse_color(style.get("outline-color", "")) or (
                parse_color(color_match.group(0)) if color_match else None)
            if outline_color is not None:
                args.append(f"outlineColor = {self.color_literal(outline_color)}")
            outline_offset = parse_length(style.get("outline-offset", ""))
            if outline_offset is not None:
                args.append(f"outlineOffset = {outline_offset:.2f}")
            outline_style = (style.get("outline-style", "") + " " + outline_value).lower()
            if "dotted" in outline_style:
                args.append("outlineStyle = 1")
            elif "dashed" in outline_style:
                args.append("outlineStyle = 2")
            elif "double" in outline_style:
                args.append("outlineStyle = 3")

    def text_shadow(self, style: Style) -> tuple[int, float, float, float] | None:
        value = style.get("text-shadow", "").strip()
        if not value or value == "none":
            return None
        layer = _split_top_level(value)[0].strip()
        tokens = _split_ws_top_level(layer)
        color = None
        lengths: list[float] = []
        for token in tokens:
            parsed = parse_color(token)
            if parsed is not None and color is None:
                color = parsed
                continue
            parsed_length = parse_length(token)
            if parsed_length is not None:
                lengths.append(parsed_length)
        if len(lengths) < 2:
            return None
        if color is None:
            color = parse_color(style.get("color", "")) or 0xFF000000
        blur = lengths[2] if len(lengths) > 2 else 0.0
        return color, lengths[0], lengths[1], blur

    def text_state_source(self, element: Element, rules: list[Rule], variables: dict[str, str],
                          pseudo: str) -> tuple[int | None, Element | None]:
        """The colour a text node takes under `pseudo`, and the element whose state supplies it.

        A scoped rule supplies its colour from the element it names. Otherwise the element's own
        rule supplies it. A child whose base colour matches its parent's takes the parent's colour,
        so the value travels with the text node the converter emits.
        """
        key = (pseudo, id(element))
        if key in self.text_state_cache:
            return self.text_state_cache[key]
        style = declared_style(element, rules, variables, self.width, [], "style.css")
        color, owner = self.scoped_state_colour(element, rules, variables, pseudo)
        if color is None:
            color = parse_color(state_style(element, rules, variables, pseudo, []).get("color", ""))
            owner = element if color is not None else None
        parent = element.parent
        if color is None and parent is not None:
            parent_style = declared_style(parent, rules, variables, self.width, [], "style.css")
            if style.get("color", "") == parent_style.get("color", ""):
                color, owner = self.text_state_source(parent, rules, variables, pseudo)
        self.text_state_cache[key] = (color, owner)
        return color, owner

    def scoped_state_colour(self, element: Element, rules: list[Rule], variables: dict[str, str],
                            pseudo: str) -> tuple[int | None, Element | None]:
        """The `color` of a scoped state rule that names an element this one follows, and that element."""
        color: int | None = None
        owner: Element | None = None
        for rule in rules:
            if pseudo not in rule.selector or rule.media_max is not None:
                continue
            split = hover_scope_split(rule.selector, pseudo)
            if split is None or not selector_matches(element, split[1]):
                continue
            matches = hover_scope_matches(element, [rule], pseudo)
            if not matches:
                continue
            for name, value, _ in rule.declarations:
                if name != "color":
                    continue
                clean, _ = split_important(value)
                resolved, ok = resolve_vars(clean, variables)
                if ok:
                    color = parse_color(resolved)
                    owner = matches[0][0]
        return color, owner

    def add_state_text(self, args: list[str], element: Element, rules: list[Rule],
                       variables: dict[str, str], pseudo: str, prefix: str) -> None:
        """Carry the colour a text node takes under `pseudo`, and the element that supplies it."""
        color, owner = self.text_state_source(element, rules, variables, pseudo)
        if color is None or owner is None:
            return
        args.append(f"{prefix}TextColor = 0x{color:08X}")
        key = self.key(owner)
        args.append(f'{prefix}Scope = "{key}"')
        if key == getattr(element, f"{prefix}_scope", ""):
            setattr(element, f"{prefix}_scope_used", True)

    def add_hover_text(self, args: list[str], element: Element, rules: list[Rule],
                       variables: dict[str, str]) -> None:
        self.add_state_text(args, element, rules, variables, ":hover", "hover")

    def add_active_text(self, args: list[str], element: Element, rules: list[Rule],
                        variables: dict[str, str]) -> None:
        self.add_state_text(args, element, rules, variables, ":active", "active")

    def report_text_colour_states(self, element: Element, rules: list[Rule],
                                  variables: dict[str, str], code: str) -> None:
        """Report text colours under :hover and :active that the emitted code does not carry.

        A text node carries its state colour through add_hover_text and add_active_text. Any
        other element with text and a state colour is reported here.
        """
        has_text = bool(direct_text(element, False).strip()) or any(
            isinstance(child, Element) and child.tag in INLINE_TEXT for child in element.children)
        for pseudo, carried in ((":hover", "hoverTextColor"), (":active", "activeTextColor")):
            color = self.text_state_source(element, rules, variables, pseudo)[0]
            if has_text and color is not None and carried not in code:
                entry = ("index.html", element.line, f"color: #{color >> 8:06X} on {pseudo}",
                         f"text colour under {pseudo} is not converted for this element", "ignored")
                if entry not in self.unsupported:
                    self.unsupported.append(entry)

    def ua_style(self, element: Element, style: Style) -> Style:
        """The style with the browser's default values for the element's tag, where CSS is silent.

        Only the tags a browser styles by default are touched, and only the properties the author
        did not declare, so every CSS rule still wins. The result is a copy: the cached declared
        style keeps its values, and the defaults carry no origin, so reports ignore them."""
        tag = element.tag
        declared = style.origins
        values = dict(style.values)
        size = font_size(style, 16.0)
        decorated = "text-decoration-line" in declared
        has_href = bool(element.attr("href").strip())

        def unset(*names: str) -> bool:
            return not any(name in declared for name in names)

        if tag in {"b", "strong"} and unset("font-weight"):
            values["font-weight"] = str(bolder_weight(numeric_weight(style.get("font-weight", "400"), 400)))
        if tag in ITALIC_TAGS and unset("font-style", "font"):
            values["font-style"] = "italic"
        if tag in UNDERLINE_TAGS and not decorated:
            values["text-decoration-line"] = "underline"
        if tag in STRIKE_TAGS and not decorated:
            values["text-decoration-line"] = "line-through"
        if tag == "a" and has_href:
            if unset("color"):
                values["color"] = LINK_COLOR
            if not decorated:
                values["text-decoration-line"] = "underline"
        if tag == "mark":
            if unset("color"):
                values["color"] = MARK_COLOR
            if unset("background-color", "background"):
                values["background-color"] = MARK_BACKGROUND
        if tag in MONO_TAGS and unset("font-family"):
            values["font-family"] = "monospace"
        if tag in MONO_TAGS and unset("font-size") and abs(size - 16.0) < 0.01:
            values["font-size"] = "13px"
        if tag in {"small", "sub", "sup"} and unset("font-size"):
            values["font-size"] = f"{size / 1.2:.3f}px"
        if tag == "big" and unset("font-size"):
            values["font-size"] = f"{size * 1.2:.3f}px"
        return Style(values=values, origins=dict(declared))

    def report_run(self, element: Element, prop: str, message: str, fallback: str = "ignored") -> None:
        entry = ("index.html", element.line, prop, message, fallback)
        if entry not in self.unsupported:
            self.unsupported.append(entry)

    def collect_runs(self, element: Element, face: RunFace, box: RunBox, rules: list[Rule],
                     variables: dict[str, str], pieces: list[RunPiece]) -> None:
        """Append the text under an element to the pieces, in order. Each inline child takes its
        style from the face and box its parent passes down. Children a run cannot draw are reported."""
        for child in element.children:
            if isinstance(child, str):
                pieces.append(RunPiece(child, face, box))
                continue
            if child.tag == "br":
                pieces.append(RunPiece("\n", face, box, hard=True))
                continue
            if child.tag in RUN_DROPPED_TAGS:
                self.report_run(child, f"<{child.tag}> inside text",
                                "is not drawn inside a text run yet; it is left out")
                continue
            if child.tag not in RUN_CONTAINERS:
                continue
            child_style = declared_style(child, rules, variables, self.width, self.unsupported, "style.css")
            display = child_style.get("display", "")
            # The raw value tells inline-flex from flex, which Style.get reports as flex.
            raw_display = child_style.values.get("display", "").strip().lower()
            if display == "none":
                continue
            if raw_display in {"block", "flex", "grid", "table", "list-item"}:
                self.report_run(child, f"display: {display}", "a block inside text is flattened into the run",
                                "flattened")
            if raw_display in ATOMIC_INLINE_DISPLAYS:
                self.report_run(child, f"display: {raw_display}",
                                "a box inside a text run is drawn as text; its own width and height are not used",
                                "approximated")
            if child.tag == "abbr" and child.attr("title").strip():
                self.report_run(child, "abbr title", "the dotted underline of an abbreviation is not drawn yet")
            child_face, child_box, edges = self.run_face(child, child_style, face, box, rules, variables)
            start = len(pieces)
            quotes = QUOTES[quote_level(child) % 2] if child.tag == "q" else None
            if quotes is not None:
                pieces.append(RunPiece(quotes[0], child_face, child_box))
            self.collect_runs(child, child_face, child_box, rules, variables, pieces)
            if quotes is not None:
                pieces.append(RunPiece(quotes[1], child_face, child_box))
            if edges is not None and edges.decorated and len(pieces) - start > 1:
                self.report_run(child, f"<{child.tag}> box",
                                "a border, radius or padding over several runs is drawn around each run",
                                "approximated")
            if edges is not None and len(pieces) == start and (edges.margin_left or edges.margin_right):
                self.report_run(child, f"<{child.tag}> margin", MARGIN_LOST)
            if edges is not None and len(pieces) > start:
                last = len(pieces) - 1
                for index in {start, last}:
                    piece = pieces[index]
                    if piece.hard or not edges.decorated or piece.box.decorated:
                        continue
                    piece.box = replace(piece.box, border=edges.border, border_color=edges.border_color,
                                        radius=edges.radius, pad_x=edges.pad_x, pad_y=edges.pad_y)
                # Margins add up when inline boxes nest, so each one adds to what its run already carries.
                if edges.margin_left:
                    first = pieces[start]
                    first.box = replace(first.box, margin_left=first.box.margin_left + edges.margin_left)
                if edges.margin_right:
                    final = pieces[last]
                    final.box = replace(final.box, margin_right=final.box.margin_right + edges.margin_right)

    def run_state_colour(self, child: Element, rules: list[Rule], variables: dict[str, str],
                         pseudo: str) -> int | None:
        """The colour an inline child takes under `pseudo` from its own rule, or None.

        A span is drawn over its own glyphs, so it can follow only the pointer over those glyphs.
        A rule that names another element as the state's source has nothing of its own to follow:
        it is reported and not converted."""
        key = ("run" + pseudo, id(child))
        if key not in self.text_state_cache:
            color, _ = self.scoped_state_colour(child, rules, variables, pseudo)
            if color is not None:
                self.report_run(child, f"color on {pseudo} of another element",
                                "a text run takes its state colour only from its own rule, "
                                "so a rule that names another element is not converted")
                color = None
            else:
                color = parse_color(state_style(child, rules, variables, pseudo, []).get("color", ""))
            self.text_state_cache[key] = (color, None)
        return self.text_state_cache[key][0]

    def run_face(self, child: Element, own: Style, parent: RunFace, parent_box: RunBox,
                 rules: list[Rule], variables: dict[str, str]) -> tuple[RunFace, RunBox, RunBox | None]:
        """The face an inline child draws its text in, the box that paints behind the text, and, when
        the child has a border, radius or padding, the edges drawn at its first and last run.

        Only a property the child declares, or a browser default for its tag, changes the parent's
        face. The rest is inherited from the run around it, as CSS inherits it."""
        tag = child.tag
        declared = own.origins
        decorated = "text-decoration-line" in declared
        tokens = set(own.get("text-decoration-line", "").lower().split()) if decorated else set()
        has_href = bool(child.attr("href").strip())
        if "font-weight" in declared:
            weight = numeric_weight(own.get("font-weight", ""), parent.weight)
        elif tag in {"b", "strong"}:
            weight = bolder_weight(parent.weight)
        else:
            weight = parent.weight
        if "font-style" in declared or "font" in declared:
            italic = italic_of(own)
        else:
            italic = parent.italic or tag in ITALIC_TAGS
        underline = parent.underline or "underline" in tokens or (
            not decorated and (tag in UNDERLINE_TAGS or (tag == "a" and has_href)))
        strike = parent.strike or "line-through" in tokens or (not decorated and tag in STRIKE_TAGS)
        if "overline" in tokens:
            self.report_run(child, "text-decoration: overline", "overline is not drawn inside text yet")
        # A colour the child sets itself does not inherit the hover or active colour of its parent.
        colour_set = "color" in declared or (tag == "a" and has_href) or tag == "mark"
        color = parent.color
        if "color" in declared:
            parsed = parse_color(own.get("color", ""))
            color = parsed if parsed is not None else color
        elif tag == "a" and has_href:
            color = parse_color(LINK_COLOR)
        elif tag == "mark":
            color = parse_color(MARK_COLOR)
        if "font-family" in declared:
            family = self.font_family_for(own.get("font-family", ""), weight, italic)
        elif tag in MONO_TAGS:
            family = font_family_index("monospace")
        else:
            family = parent.family
        if "font-size" in declared:
            size = font_size(own, parent.size)
        elif tag in {"small", "sub", "sup"}:
            size = parent.size / 1.2
        elif tag == "big":
            size = parent.size * 1.2
        elif tag in MONO_TAGS and abs(parent.size - 16.0) < 0.01:
            size = 13.0
        else:
            size = parent.size
        shift = parent.shift
        vertical = own.get("vertical-align", "").strip().lower() if "vertical-align" in declared else ""
        if vertical == "super" or (not vertical and tag == "sup"):
            shift = parent.shift + parent.size / 3 + 1
        elif vertical == "sub" or (not vertical and tag == "sub"):
            shift = parent.shift - (parent.size / 5 + 1)
        elif vertical and vertical != "baseline":
            raised = text_length(vertical, parent.size)
            if raised is None:
                self.report_run(child, f"vertical-align: {vertical}",
                                "keyword alignment is not converted inside text", "baseline")
            else:
                shift = parent.shift + raised
        transform = (own.get("text-transform", "").strip().lower()
                     if "text-transform" in declared else parent.transform)
        if "letter-spacing" in declared and own.get("letter-spacing", "normal") not in {"normal", "0", "0px"}:
            self.report_run(child, "letter-spacing", "letter spacing inside text is not converted yet")
        if "text-shadow" in declared:
            self.report_run(child, "text-shadow", "text shadow inside text is not converted yet")
        hover = self.run_state_colour(child, rules, variables, ":hover")
        active = self.run_state_colour(child, rules, variables, ":active")
        if not colour_set:
            hover = hover if hover is not None else parent.hover
            active = active if active is not None else parent.active
        own_fill = background(own, self.unsupported, "style.css", child.line)
        if own_fill is None and tag == "mark" and "background-color" not in declared and "background" not in declared:
            own_fill = parse_color(MARK_BACKGROUND)
        paint = own_fill if own_fill is not None else parent_box.background
        message = parent_box.message
        if tag == "a" and has_href:
            message = self.link_message(child, tag) or 0
        border_width, border_color = border(own, self.unsupported, "style.css", child.line)
        radius = radius_length(own, None, None)
        top, right, bottom, left = padding_edges(own, self.width)
        if abs(left - right) > 0.01 or abs(top - bottom) > 0.01:
            self.report_run(child, "padding", "uneven padding inside text is drawn with its average", "averaged")
        pad_x = (left + right) / 2
        pad_y = (top + bottom) / 2
        # An inline box ignores its vertical margins, so only the sides move the text beside it.
        _, margin_right, _, margin_left = margin_edges(own, self.width)
        edges = None
        if border_width or radius or pad_x or pad_y or margin_left or margin_right:
            edges = RunBox(border=border_width, border_color=border_color, radius=radius, pad_x=pad_x, pad_y=pad_y,
                           margin_left=margin_left, margin_right=margin_right)
        return (RunFace(weight=weight, italic=italic, underline=underline, strike=strike, color=color,
                        family=family, size=size, shift=shift, transform=transform,
                        hover=hover, active=active),
                RunBox(background=paint, message=message),
                edges)

    def text_runs(self, element: Element, style: Style, size: float, preserve: bool, rules: list[Rule],
                  variables: dict[str, str], split: bool) -> list[tuple[str, list[tuple[int, int, RunStyle]]]]:
        """The lines of a text element, each with the spans that style it. Split starts a new line at
        each br, as a paragraph does; otherwise a br is a newline inside the one line."""
        base = RunFace(weight=numeric_weight(style.get("font-weight", "400"), 400), italic=italic_of(style),
                       underline=has_decoration(style, "underline"),
                       strike=has_decoration(style, "line-through"), color=text_color(style),
                       family=self.font_family_for(style.get("font-family", ""), numeric_weight(style.get("font-weight", "400"), 400), italic_of(style)), size=size, shift=0.0,
                       transform=style.get("text-transform", "").strip().lower())
        if element.tag in {"sub", "sup"}:
            self.report_run(element, f"vertical-align: {element.tag}",
                            "a text that is its own node keeps the baseline", "baseline")
        pieces: list[RunPiece] = []
        self.collect_runs(element, base, RunBox(), rules, variables, pieces)
        problems: set[str] = set()
        lines = run_lines(pieces, base, preserve, split, problems)
        for problem in sorted(problems):
            self.report_run(element, f"<{element.tag}> inside text", problem)
        capped = []
        for value, spans in lines:
            if len(spans) > RUN_SPAN_CAP:
                self.report_run(element, f"<{element.tag}> text runs",
                                f"more than {RUN_SPAN_CAP} styled runs in one text; the rest keep the text's own style")
                spans = spans[:RUN_SPAN_CAP]
            capped.append((value, spans))
        return capped

    def text_spans_arg(self, spans: list[tuple[int, int, RunStyle]]) -> str:
        literals = [self.span_literal(start, end, style) for start, end, style in spans]
        return f"textSpans = [{', '.join(literals)}]"

    def span_literal(self, start: int, end: int, style: RunStyle) -> str:
        parts = [str(start), str(end)]
        if style.weight:
            parts.append(f"weight = {style.weight}")
        names = [name for bit, name in SPAN_FLAG_NAMES if style.flags & bit]
        if names:
            parts.append(f"flags = {' + '.join(names)}")
        if style.family != -1:
            parts.append(f"family = {style.family}")
        if style.size:
            parts.append(f"fontSize = {kes_double(style.size)}")
        if style.color:
            parts.append(f"color = {self.color_literal(style.color)}")
        if style.background:
            parts.append(f"background = {self.color_literal(style.background)}")
        if style.shift:
            parts.append(f"shift = {kes_double(style.shift)}")
        if style.pad_x:
            parts.append(f"padX = {kes_double(style.pad_x)}")
        if style.pad_y:
            parts.append(f"padY = {kes_double(style.pad_y)}")
        if style.border:
            parts.append(f"border = {kes_double(style.border)}")
        if style.border_color:
            parts.append(f"borderColor = {self.color_literal(style.border_color)}")
        if style.radius:
            parts.append(f"radius = {kes_double(style.radius)}")
        if style.message:
            parts.append(f"message = {style.message}")
        if style.hover_color:
            parts.append(f"hoverColor = {self.color_literal(style.hover_color)}")
        if style.active_color:
            parts.append(f"activeColor = {self.color_literal(style.active_color)}")
        if style.margin_left:
            parts.append(f"marginLeft = {kes_double(style.margin_left)}")
        if style.margin_right:
            parts.append(f"marginRight = {kes_double(style.margin_right)}")
        return f"textSpan({', '.join(parts)})"

    def add_text_style(self, args: list[str], style: Style, size: float, shrink: float = 0.0,
                       min_height: float = 0.0, box: bool = False) -> None:
        """The style arguments of a text node. A text node inside a container (`box`) leaves the border,
        radius and padding to the container, which draws them once."""
        args.append(f"shrink = {kes_double(shrink)}")
        if min_height:
            set_named_arg(args, "minHeight", f"{kes_double(min_height)}")
        mode = style.get("white-space", "normal")
        args.append(f"whiteSpace = {WHITE_SPACE.get(mode, 1)}")
        overflow_wrap = style.get("overflow-wrap", "").strip().lower()
        if overflow_wrap in {"break-word", "anywhere"}:
            args.append(f"overflowWrap = {1 if overflow_wrap == 'break-word' else 2}")
        if not box:
            self.add_border_style(args, style, outline=False)
        font_style = (style.get("font-style", "") + " " + style.get("font", "")).lower()
        if "italic" in font_style or "oblique" in font_style:
            args.append("italic = true")
        shadow = self.text_shadow(style)
        if shadow is not None:
            color, offset_x, offset_y, blur = shadow
            self.carried_text_shadows.add(style.origins.get("text-shadow", ("style.css", 0)))
            args.append(f"textShadowColor = {self.color_literal(color)}")
            if offset_x:
                args.append(f"textShadowX = {offset_x:.2f}")
            if offset_y:
                args.append(f"textShadowY = {offset_y:.2f}")
            if blur:
                args.append(f"textShadowBlur = {blur:.2f}")
        indent = text_length(style.get("text-indent", ""), size)
        if indent is not None and indent != 0:
            args.append(f"textIndent = {indent:.2f}")
        word_spacing = text_length(style.get("word-spacing", ""), size)
        if word_spacing is not None and word_spacing != 0:
            args.append(f"wordSpacing = {word_spacing:.2f}")
        decoration_lines = set(style.get("text-decoration-line", "").strip().lower().split())
        decor_code = (1 if "underline" in decoration_lines else 0) | \
                     (2 if "line-through" in decoration_lines else 0) | \
                     (4 if "overline" in decoration_lines else 0)
        if decor_code:
            args.append(f"textDecoration = {decor_code}")
            decor_color = parse_color(style.get("text-decoration-color", ""))
            if decor_color is not None:
                args.append(f"decorationColor = {self.color_literal(decor_color)}")
            thickness_text = style.get("text-decoration-thickness", "").strip().lower()
            thickness = None
            if thickness_text not in {"", "auto", "from-font"}:
                thickness = (parse_length(thickness_text, size)
                             if thickness_text.endswith("%")
                             else parse_length(thickness_text))
            if thickness is not None and thickness > 0:
                args.append(f"decorationThickness = {thickness:.2f}")
            offset = parse_length(style.get("text-underline-offset", ""))
            if offset is not None:
                args.append(f"decorationOffset = {offset:.2f}")
            decor_style = style.get("text-decoration-style", "").strip().lower()
            decor_style_code = text_decoration_style_code(decor_style)
            if decor_style_code is None:
                file, line = style.origins.get("text-decoration-style", ("style.css", 1))
                issue = (file, line, f"text-decoration-style: {decor_style}",
                         "unsupported text-decoration-style", "solid")
                if issue not in self.unsupported:
                    self.unsupported.append(issue)
            elif decor_style_code:
                args.append(f"decorationStyle = {decor_style_code}")
        word_break = style.get("word-break", "").strip().lower()
        if word_break == "break-all":
            args.append("wordBreak = 1")
        elif word_break == "keep-all":
            args.append("wordBreak = 2")
        text_align = {"left": 0, "center": 1, "right": 2}.get(style.get("text-align", ""), 0)
        if text_align:
            args.append(f"textAlign = {text_align}")
        letter_spacing = style.get("letter-spacing", "").strip().lower()
        if letter_spacing and letter_spacing != "normal":
            amount = None
            try:
                if letter_spacing.endswith("px"):
                    amount = float(letter_spacing[:-2])
                elif letter_spacing.endswith("rem"):
                    amount = float(letter_spacing[:-3]) * 16.0
                elif letter_spacing.endswith("em"):
                    amount = float(letter_spacing[:-2]) * size
                elif letter_spacing.endswith("%"):
                    amount = float(letter_spacing[:-1]) * size / 100.0
            except ValueError:
                amount = None
            if amount is not None:
                args.append(f"letterSpacing = {amount:.2f}")
        line_height = style.get("line-height")
        if line_height and line_height != "normal":
            ratio = line_height_ratio(line_height, size)
            if ratio is not None:
                args.append(f"lineHeight = {kes_double(ratio)}")
            else:
                file, line = style.origins.get("line-height", ("style.css", 1))
                self.unsupported.append((file, line, f"line-height: {line_height}", "unsupported or invalid line height", "font metrics"))
        opacity = style.get("opacity")
        if opacity:
            try:
                if float(opacity) != 1.0:
                    args.append(f"opacity = {float(opacity):.2f}")
            except ValueError:
                pass
        weight = style.get("font-weight")
        if weight:
            try:
                args.append(f"fontWeight = {float(weight):.0f}")
            except ValueError:
                pass
        family = style.get("font-family", "")
        family_index = self.font_family_for(family, numeric_weight(style.get("font-weight", "400"), 400), italic_of(style))
        if family_index:
            args.append(f"fontFamily = {family_index}")
        cursor_name = style.get("cursor", "").strip()
        asset = cursor_asset(self.source, self.out, cursor_name)
        if asset is not None:
            args.append(f'cursorImage = "{asset[0]}"')
            args.append(f"cursorHotspotX = {asset[1][0]:.1f}")
            args.append(f"cursorHotspotY = {asset[1][1]:.1f}")
        elif cursor_name in CSS_CURSORS:
            args.append(f"cursor = {CSS_CURSORS[cursor_name]}")

    def add_text_overflow(self, args: list[str], style: Style, element: Element,
                          available: float | None) -> None:
        """Single-line `text-overflow: ellipsis` on a clipped block."""
        value = style.get("text-overflow", "").strip().lower()
        if "ellipsis" not in value.split():
            return
        if not clips_overflow(style):
            return
        file, line = style.origins.get("text-overflow", ("style.css", element.line))
        if style.get("white-space", "normal").strip() != "nowrap":
            self.unsupported.append((file, line, "text-overflow: ellipsis",
                                     "only single-line nowrap ellipsis is supported", "ignored"))
            return
        if available is None or available <= 0.0:
            self.unsupported.append((file, line, "text-overflow: ellipsis",
                                     "indefinite containing block width", "ignored"))
            return
        args.append("textOverflow = 1")
        if not any(item.startswith("width = ") for item in args):
            args.append(f"width = {available:.1f}")

    def clip_reference_size(self, values: dict[str, str]) -> tuple[float | None, float | None]:
        """Border-box size of an emitted node, undoing content-box sizing."""
        width = numeric_arg(values, "width")
        height = numeric_arg(values, "height")
        if values.get("boxSizing") != "1":
            return width, height
        pad = numeric_arg(values, "padding") or 0.0
        pad_left = numeric_arg(values, "paddingLeft")
        pad_right = numeric_arg(values, "paddingRight")
        pad_top = numeric_arg(values, "paddingTop")
        pad_bottom = numeric_arg(values, "paddingBottom")
        border = numeric_arg(values, "borderWidth") or 0.0
        border_left = numeric_arg(values, "borderSideLeft")
        border_right = numeric_arg(values, "borderSideRight")
        border_top = numeric_arg(values, "borderSideTop")
        border_bottom = numeric_arg(values, "borderSideBottom")
        if width is not None:
            width += (pad if pad_left is None else pad_left) + (pad if pad_right is None else pad_right)
            width += (border if border_left is None else border_left) + (
                border if border_right is None else border_right)
        if height is not None:
            height += (pad if pad_top is None else pad_top) + (pad if pad_bottom is None else pad_bottom)
            height += (border if border_top is None else border_top) + (
                border if border_bottom is None else border_bottom)
        return width, height

    def apply_backdrop_filter(self, code: str, element: Element, rules: list[Rule],
                              variables: dict[str, str]) -> str:
        """Attach a backdrop-filter's blur and colour functions to a box, row or column.

        The engine blurs what is painted behind the node and saturates the
        result. Other nodes and other filter functions stay unconverted, and
        the report names them.
        """
        body = code.rstrip()
        if not body.endswith(")"):
            return code
        style = self.node_styles.get(id(element))
        if style is None:
            style = declared_style(element, rules, variables, self.width, [], "style.css")
        value = style.get("backdrop-filter", "").strip()
        if not value or value.lower() == "none":
            return code
        file, line = style.origins.get("backdrop-filter", ("style.css", element.line))
        plan = parse_backdrop_filter(value)
        for issue in plan.issues:
            self.unsupported.append((file, line, f"backdrop-filter: {value}", issue, "unfiltered"))
        if not body.startswith(("box(", "row(", "column(")):
            self.unsupported.append((file, line, f"backdrop-filter: {value}",
                                     "only box, row and column nodes take a backdrop filter",
                                     "unfiltered"))
            return code
        extra = []
        if plan.blur > 0.0:
            extra.append(f"backdropBlur = {kes_double(plan.blur)}")
        if plan.saturate is not None:
            extra.append(f"backdropSaturate = {kes_double(plan.saturate)}")
        if plan.matrix is not None:
            extra.append("backdropMatrix = [" + ", ".join(kes_double(v) for v in plan.matrix) + "]")
        if not extra:
            return code
        return body[:-1] + ", " + ", ".join(extra) + ")" + ("\n" if code.endswith("\n") else "")

    def apply_filter_layers(self, code: str, element: Element, rules: list[Rule],
                            variables: dict[str, str]) -> str:
        """Attach a filter's blur and drop-shadow to a box, row or column.

        The engine blurs the node with everything it paints and draws the shadow
        under it. The colour functions listed after the shadow reach the shadow
        colour here, as CSS applies them to the shadow; the ones listed before it
        do not. Ancestors' colour passes recolour the shadow with their colours.
        """
        style = self.node_styles.get(id(element))
        if style is None:
            style = declared_style(element, rules, variables, self.width, [], "style.css")
        value = style.get("filter", "").strip()
        if not value or value.lower() == "none":
            return code
        if parse_filter_chain(value)[1] is not None:
            # The colour pass has already reported the whole value as ignored.
            return code
        file, line = style.origins.get("filter", ("style.css", element.line))
        colour = parse_color(style.get("color", ""))
        plan = parse_filter_layers(value, 0x000000FF if colour is None else colour)
        return self.add_filter_layers(code, plan, f"filter: {value}", file, line)

    def add_filter_layers(self, code: str, plan: FilterLayers, label: str, file: str, line: int) -> str:
        """Add a parsed blur or drop-shadow to an emitted box, row or column expression."""
        if plan.blur <= 0.0 and plan.shadow is None:
            return code
        body = code.rstrip()
        if not body.endswith(")"):
            return code
        if not body.startswith(("box(", "row(", "column(")):
            self.unsupported.append((file, line, label,
                                     "only box, row and column nodes take a blur or drop-shadow",
                                     "unfiltered"))
            return code
        extra = []
        if plan.blur > 0.0:
            extra.append(f"filterBlur = {kes_double(plan.blur)}")
        if plan.shadow is not None:
            x, y, radius, shadow_colour = plan.shadow
            extra.append(f"filterShadowX = {kes_double(x)}")
            extra.append(f"filterShadowY = {kes_double(y)}")
            if radius > 0.0:
                extra.append(f"filterShadowBlur = {kes_double(radius)}")
            extra.append(f"filterShadowColor = 0x{shadow_colour:08X}")
        return body[:-1] + ", " + ", ".join(extra) + ")" + ("\n" if code.endswith("\n") else "")

    def apply_clip_path(self, code: str, element: Element, rules: list[Rule],
                        variables: dict[str, str]) -> str:
        """Attach a resolved clip-path to an emitted node.

        The engine clips the own paint through the inset and the content
        through a matching scissor plus clip-chain record. A square centred
        circle reuses the node's scalar radius and forces `clip` so fill,
        image and children share the same circular boundary.
        """
        body = code.rstrip()
        if not body.endswith(")"):
            return code
        style = self.node_styles.get(id(element))
        if style is None:
            style = declared_style(element, rules, variables, self.width, [], "style.css")
        value = style.get("clip-path", "").strip()
        if not value or value.lower() == "none":
            return code
        if not body.startswith(("box(", "row(", "column(", "image(")):
            file, line = style.origins.get("clip-path", ("style.css", element.line))
            self.unsupported.append((file, line, f"clip-path: {value}",
                                     "only box, flex/grid container and image nodes are converted",
                                     "unclipped"))
            return code
        open_index = body.index("(")
        close_index = body.rfind(")")
        parts = split_call_args(body[open_index + 1:close_index])
        values = call_arg_values(parts)
        width, height = self.clip_reference_size(values)
        plan = parse_clip_path(value, width, height)
        file, line = style.origins.get("clip-path", ("style.css", element.line))
        if plan.issue is not None:
            self.unsupported.append((file, line, f"clip-path: {value}", plan.issue, "unclipped"))
            return code
        if plan.kind == "inset" and plan.inset is not None:
            inset = plan.inset
            extra = (f"clipInset = [{inset.top:.2f}, {inset.right:.2f}, "
                     f"{inset.bottom:.2f}, {inset.left:.2f}]")
            return body[:-1] + ", " + extra + ")" + ("\n" if code.endswith("\n") else "")
        if plan.kind == "circle" and plan.circle is not None:
            circle = plan.circle
            radius_name = re.compile(
                r"^\s*(?:radius|radiusTL|radiusTR|radiusBL|radiusBR|radiusPercentX|radiusPercentY)\s*=")
            # A square centred at half its side maps exactly to the node's
            # rounded box; keep that cheaper raster path and mark the clip as
            # a clip-path so absolutely positioned descendants are clipped.
            inscribed = (
                width is not None and height is not None
                and abs(width - height) <= 0.01
                and abs(circle.center_x - width / 2.0) <= 0.01
                and abs(circle.center_y - height / 2.0) <= 0.01
                and abs(circle.radius - width / 2.0) <= 0.01)
            if inscribed:
                kept = [part for part in parts if not radius_name.match(part)]
                inner = ",".join(kept).rstrip()
                extra = (f"radius = {circle.radius:.2f}, clip = true, "
                         "clipPathClip = true")
            else:
                # Keep the exact circle through the clip chain; rounding a
                # non-square box would silently turn it into an ellipse.
                inner = ",".join(parts).rstrip()
                extra = (f"clipCircle = [{circle.center_x:.2f}, "
                         f"{circle.center_y:.2f}, {circle.radius:.2f}]")
            args_text = f"{inner}, {extra}" if inner else extra
            if code.endswith("\n") and not body.endswith("\n"):
                return body[:open_index + 1] + args_text + ")\n"
            return body[:open_index + 1] + args_text + ")"
        return code

    def add_shadow_args(self, args: list[str], style: Style) -> None:
        layers = shadow_layers(style)
        if len(layers) > 8:
            file, line = style.origins.get("box-shadow", ("style.css", 0))
            entry = (file, line, f"box-shadow: {style.get('box-shadow')}",
                     "keeps only the first eight shadow layers", "ignored")
            if entry not in self.unsupported:
                self.unsupported.append(entry)
        for index, layer in enumerate(layers[:3]):
            prefix = ("shadow", "shadow2", "shadow3")[index]
            args.append(f"{prefix}Color = 0x{layer[0]:08X}")
            args.append(f"{prefix}X = {layer[1]:.1f}")
            args.append(f"{prefix}Y = {layer[2]:.1f}")
            args.append(f"{prefix}Blur = {layer[3]:.1f}")
            if layer[4]:
                args.append(f"{prefix}Spread = {layer[4]:.1f}")
            if layer[5]:
                args.append(f"{prefix}Inset = true")
        extra = layers[3:8]
        if extra:
            items = ", ".join(
                f"ShadowLayer(0x{layer[0]:08X}, {layer[1]:.1f}, {layer[2]:.1f}, {layer[3]:.1f}, "
                f"{layer[4]:.1f}, {'true' if layer[5] else 'false'})" for layer in extra)
            args.append(f"extraShadows = [{items}]")

    def color_literal(self, color: int | None) -> str:
        if color is None or color == 0:
            return "0"
        return f"0x{color:08X}"

    def filtered_asset_name(self, name: str, key: str) -> str:
        """Give a generated SVG asset a filter-specific filename.

        Several elements can share one source asset but need different colour
        transforms, so the filtered variants must not overwrite each other.
        Raster assets use `filtered_raster_copy` instead, which caches one copy
        per source and composed chain.
        """
        if not self.filter_chain:
            return name
        path = Path(name)
        return f"{path.stem}-{key}{path.suffix}"

    def transcode_image(self, asset: Path, line: int, context: str) -> Path:
        """Write the PNG a browser would show for `asset`, for the engine to read.

        Pillow decodes the formats the engine lacks (WebP, AVIF, TIFF, ICO) and applies the EXIF orientation
        and the color profile that the engine ignores. A file Pillow cannot decode stays as it is; the engine
        then draws its placeholder, and the report says so.
        """
        if Image is None:
            self.unsupported.append(("index.html", line, context,
                                     f"{asset.suffix.lower()} needs Pillow to transcode; the engine draws a placeholder",
                                     "placeholder"))
            return asset
        data = asset.read_bytes()
        digest = hashlib.sha1(data).hexdigest()[:12]
        target_dir = self.out / "transcoded"
        target_dir.mkdir(parents=True, exist_ok=True)
        target = target_dir / f"{asset.stem}-{digest}.png"
        if target not in self.transcode_notes:
            try:
                with Image.open(asset) as image:
                    pixels, note = normalized_raster(image, raster_keeps_alpha(image))
                    signals = None if image.info.get("icc_profile") else avif_color_signals(data)
                pixels.save(target, "PNG")
            except Exception:
                self.unsupported.append(("index.html", line, context,
                                         f"{asset.suffix.lower()} could not be decoded; the engine draws a placeholder",
                                         "placeholder"))
                return asset
            if signals is not None and signals not in SRGB_CICP:
                note = (f"CICP color primaries {signals[0]} and transfer {signals[1]} are not converted; "
                        "stored values are drawn")
            self.transcode_notes[target] = note
            if note:
                self.unsupported.append(("index.html", line, context, note, "stored values drawn"))
        return target

    def needs_transcode(self, asset: Path) -> bool:
        """Whether the engine reads a PNG copy of `asset` instead of the file itself.

        The engine decodes the formats in ENGINE_IMAGE_SUFFIXES and draws SVG itself, but it ignores EXIF
        orientation and color profiles. Any other image format needs a copy, and so does an engine format
        whose orientation or profile a browser would apply.
        """
        suffix = asset.suffix.lower()
        if suffix == ".svg":
            return False
        if suffix not in ENGINE_IMAGE_SUFFIXES:
            return True
        if asset not in self.metadata_transcodes:
            self.metadata_transcodes[asset] = file_needs_normalizing(asset)
        return self.metadata_transcodes[asset]

    def engine_readable(self, asset: Path, reference: str, line: int, context: str) -> tuple[Path, str]:
        """The file the engine reads for `asset`, and the reference that names it in the output.

        A file the engine reads as stored keeps both. A file that needs a copy is replaced by the PNG from
        `transcode_image`, and its reference takes the `.png` suffix. A file that does not decode is returned
        unchanged, so the engine draws its placeholder.
        """
        if not self.needs_transcode(asset):
            return asset, reference
        transcoded = self.transcode_image(asset, line, context)
        if transcoded is asset:
            return asset, reference
        return transcoded, Path(reference).with_suffix(".png").as_posix()

    def filtered_raster_copy(self, source_asset: Path, line: int, context: str) -> Path:
        """Return the generated PNG for a raster asset under the active filter.

        The same source and composed chain is written once per conversion and
        reused by every `<img>` or background that needs it.  An asset Pillow
        cannot decode becomes a transparent placeholder, so the element box and
        its layout survive; the failure is reported instead of painting the
        asset unfiltered.
        """
        cache_key = (str(source_asset.resolve()), tuple(self.filter_chain))
        cached = self.filtered_rasters.get(cache_key)
        if cached is not None and cached.exists():
            return cached
        signature = filtered_raster_signature(source_asset, self.filter_chain)
        dest = (ROOT / "evidence/S2/generated" / self.source.name / "assets" /
                f"{source_asset.stem}-filter-{signature}{FILTERED_RASTER_SUFFIX}")
        try:
            note = filter_raster_asset(source_asset, dest, self.filter_chain)
        except (OSError, ValueError, RuntimeError) as error:
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(TRANSPARENT_PNG)
            self.unsupported.append(
                ("index.html", line, context,
                 f"raster asset under a CSS filter could not be filtered: {error}",
                 "transparent placeholder rather than painted unfiltered"))
        else:
            if note:
                self.unsupported.append(("index.html", line, context, note, "stored values drawn"))
        self.filtered_rasters[cache_key] = dest
        return dest

    def write_background_asset(self, source_asset: Path, dest: Path, line: int) -> None:
        """Copy a background asset, filtering SVG colours when required.

        SVG participates in the converter's exact colour path; raster pixels
        are preprocessed into a filtered PNG by `filtered_raster_copy` before
        this method is called.  An SVG that cannot be parsed for transformation
        is replaced by a transparent placeholder rather than painted unfiltered.
        """
        if self.filter_chain and source_asset.suffix.lower() == ".svg":
            parser = TreeParser()
            try:
                parser.feed(source_asset.read_text(encoding="utf-8"))
            except (OSError, UnicodeDecodeError):
                parser = None
            if parser is not None:
                svg_root = next((child for child in parser.root.children
                                 if isinstance(child, Element) and child.tag.lower() == "svg"), None)
                if svg_root is not None:
                    symbols = svg_symbol_table(svg_root)
                    self.report_svg_gaps(svg_root, source_asset.name, symbols)
                    dest.write_text(serialize_svg(svg_root, "#000000", decorate=False,
                                                  symbols=symbols, filter_ops=self.filter_chain),
                                    encoding="utf-8")
                    return
            self.unsupported.append(
                ("index.html", line, f"background-image: {source_asset.name}",
                 "SVG background under a CSS filter could not be parsed for colour transformation",
                 "transparent placeholder rather than painted unfiltered"))
            dest.write_text('<svg xmlns="http://www.w3.org/2000/svg" width="1" height="1"></svg>',
                            encoding="utf-8")
            return
        if source_asset.suffix.lower() == ".svg":
            svg_root = parse_svg_root(source_asset)
            if svg_root is not None:
                symbols = svg_symbol_table(svg_root)
                self.report_svg_gaps(svg_root, source_asset.name, symbols)
                dest.write_text(serialize_svg(svg_root, "#000000", decorate=False, symbols=symbols),
                                encoding="utf-8")
                return
        # A format outside ENGINE_IMAGE_SUFFIXES was already reported by transcode_image.
        if (source_asset.suffix.lower() in ENGINE_IMAGE_SUFFIXES and is_raster_asset(source_asset)
                and not raster_decodes(source_asset)):
            self.unsupported.append(("index.html", line, f"background-image: {source_asset.name}",
                                     "image bytes do not decode; the engine draws a placeholder",
                                     "placeholder"))
        shutil.copyfile(source_asset, dest)

    def text_transform(self, value: str, style: Style) -> str:
        return apply_text_transform(value, style.get("text-transform", "").strip().lower())


    def collapse_block_margins(self, node: Element, rules: list[Rule], variables: dict[str, str]) -> None:
        style = declared_style(node, rules, variables, self.width, self.unsupported, "style.css")
        display = style.get("display", "").strip().lower()
        block_parent = display not in {"flex", "inline-flex", "grid", "inline-grid"}
        if block_parent:
            previous_bottom = 0.0
            previous_block = False
            for child in node.children:
                if not isinstance(child, Element):
                    if isinstance(child, str) and child.strip():
                        previous_block = False
                        previous_bottom = 0.0
                    continue
                child_style = declared_style(child, rules, variables, self.width, self.unsupported, "style.css")
                child_display = child_style.get("display", "").strip().lower()
                inline = child.tag in INLINE_TEXT or child_display.startswith("inline") or child.tag in {
                    "img", "svg", "input", "button", "select", "textarea"}
                out_of_flow = (child_style.get("position", "").strip().lower() in {"absolute", "fixed"}
                               or child_style.get("float", "").strip().lower() in {"left", "right"})
                if inline or out_of_flow:
                    if not out_of_flow:
                        previous_block = False
                        previous_bottom = 0.0
                    continue
                # A child's top margin may collapse through its own first child, and its bottom
                # margin through its last child (CSS 2.2 section 8.3.1). Those absorbed margins
                # are zeroed below, so the chain head carries the collapsed value once.
                top = 0.0 if id(child) in self.absorbed_edges[0] else self.collapse_chain(child, rules, variables, 0)
                bottom = 0.0 if id(child) in self.absorbed_edges[2] else self.collapse_chain(child, rules, variables, 2)
                gap = top
                if previous_block and previous_bottom > 0.0 and top > 0.0:
                    gap = max(0.0, top - previous_bottom)
                self.set_margin_edge(child, rules, variables, 0, gap)
                self.set_margin_edge(child, rules, variables, 2, bottom)
                previous_bottom = bottom
                previous_block = True
        for child in node.children:
            if isinstance(child, Element):
                self.collapse_block_margins(child, rules, variables)

    def collapse_chain(self, node: Element, rules: list[Rule], variables: dict[str, str], index: int) -> float:
        """Return the margin that `node`'s edge presents once margins collapse through its children.

        `index` 0 is the top edge and 2 the bottom edge of the margin tuple. The margins of the
        descendants that collapse into `node` are zeroed and recorded in `absorbed_edges`; the
        caller writes the returned value onto `node` itself.
        """
        style = declared_style(node, rules, variables, self.width, self.unsupported, "style.css")
        own = margin_edges(style)[index]
        if not self.collapses_through(node, rules, variables, index):
            return own
        child = self.collapse_child(node, rules, variables, index)
        if child is None:
            return own
        below = self.collapse_chain(child, rules, variables, index)
        self.set_margin_edge(child, rules, variables, index, 0.0)
        self.absorbed_edges[index].add(id(child))
        return max(own, below)

    def collapses_through(self, node: Element, rules: list[Rule], variables: dict[str, str], index: int) -> bool:
        """True when no padding, border, float, clip, flow root or definite height stops the edge."""
        style = declared_style(node, rules, variables, self.width, self.unsupported, "style.css")
        display = style.get("display", "").strip().lower()
        if display.startswith("inline") or display in {
                "flex", "grid", "flow-root", "table", "table-cell", "table-row", "table-caption"}:
            return False
        if style.get("position", "").strip().lower() in {"absolute", "fixed"}:
            return False
        if style.get("float", "").strip().lower() in {"left", "right"}:
            return False
        for name in ("overflow", "overflow-x", "overflow-y"):
            if style.get(name, "").strip().lower() in {"hidden", "clip", "auto", "scroll", "overlay"}:
                return False
        padding = padding_edges(style)
        if index == 0:
            return padding[0] <= 0.0 and border_side(style, "top") <= 0.0
        if padding[2] > 0.0 or border_side(style, "bottom") > 0.0:
            return False
        if style.get("height", "").strip().lower() not in {"", "auto"}:
            return False
        return (first_length(style, "min-height") or 0.0) <= 0.0

    def collapse_child(self, node: Element, rules: list[Rule], variables: dict[str, str], index: int):
        """The first (top) or last (bottom) in-flow child whose margin can collapse, or None."""
        ordered = node.children if index == 0 else list(reversed(node.children))
        for child in ordered:
            if isinstance(child, str):
                if child.strip():
                    return None
                continue
            if not isinstance(child, Element):
                continue
            child_style = declared_style(child, rules, variables, self.width, self.unsupported, "style.css")
            child_display = child_style.get("display", "").strip().lower()
            if child_display == "none":
                continue
            if (child_style.get("position", "").strip().lower() in {"absolute", "fixed"}
                    or child_style.get("float", "").strip().lower() in {"left", "right"}):
                continue
            inline = child.tag in INLINE_TEXT or child_display.startswith("inline") or child.tag in {
                "img", "svg", "input", "button", "select", "textarea"}
            return None if inline else child
        return None

    def set_margin_edge(self, node: Element, rules: list[Rule], variables: dict[str, str],
                        index: int, value: float) -> None:
        current = self.margin_overrides.get(id(node))
        if current is None:
            current = margin_edges(declared_style(node, rules, variables, self.width, self.unsupported,
                                                  "style.css"))
        if abs(current[index] - value) < 1e-9:
            return
        edges = list(current)
        edges[index] = value
        self.margin_overrides[id(node)] = tuple(edges)

    def box_position_args(self, style: Style, available: float | None,
                          available_height: float | None) -> list[str]:
        """Emit the position plus inset arguments a box/image wrapper needs.

        The empty-box path and the image shim both need the same positioned
        layout a div gets, including percentage insets and the inset shorthand.
        """
        position = style.get("position", "").strip()
        if position not in {"relative", "absolute", "fixed", "sticky"}:
            return []
        if position == "sticky":
            return ["position = 2", f"top = {first_length(style, 'top') or 0.0:.1f}"]
        fixed = position == "fixed"
        args = ["position = 4" if fixed else "position = 1" if position == "absolute" else "position = 3"]
        horizontal = self.width if fixed else (available if available is not None else self.width)
        vertical = self.height if fixed else (available_height if available_height is not None
                                             else (available * 0.48 if available else self.height))

        def basis(side: str) -> float | None:
            return horizontal if side in {"left", "right"} else vertical

        positioned = {side: parse_length(style.get(side, "").strip(), basis(side))
                      for side in ("left", "top", "right", "bottom")}
        if style.get("inset") and all(value is None for value in positioned.values()):
            tokens = style.get("inset", "").split()
            horizontal_lengths = [parse_length(token, horizontal) for token in tokens]
            vertical_lengths = [parse_length(token, vertical) for token in tokens]
            if 1 <= len(tokens) <= 4 and all(value is not None for value in horizontal_lengths + vertical_lengths):
                if len(tokens) == 1:
                    edges = [tokens[0]] * 4
                elif len(tokens) == 2:
                    edges = [tokens[0], tokens[1], tokens[0], tokens[1]]
                elif len(tokens) == 3:
                    edges = [tokens[0], tokens[1], tokens[2], tokens[1]]
                else:
                    edges = tokens
                for side, token in zip(("top", "right", "bottom", "left"), edges):
                    positioned[side] = parse_length(token, basis(side))
        for side in ("left", "top", "right", "bottom"):
            value = positioned[side]
            if value is not None:
                if position in {"absolute", "fixed"} and abs(value) < 0.05:
                    args.append(f"{side} = 0.01")
                else:
                    args.append(f"{side} = {value:.1f}")
        return args

    ROLE_TAGS = {
        "nav": "navigation", "main": "main", "header": "banner",
        "footer": "contentinfo", "aside": "complementary", "form": "form",
        "article": "article", "section": "region", "dialog": "dialog",
        "ul": "list", "ol": "list", "li": "listitem",
        "table": "table", "tr": "row", "td": "cell", "th": "columnheader",
        "blockquote": "blockquote", "figure": "figure", "figcaption": "caption",
    }

    def element_style(self, element: Element, rules: list[Rule], variables: dict[str, str]) -> Style:
        """The declared style, with the placement a parent assigned to a float applied.

        The engine places an absolute child against its nearest positioned ancestor, as CSS
        does.  A static block that holds floats is therefore made relative, so that the
        floats are placed against it rather than against the window.
        """
        style = declared_style(element, rules, variables, self.width, self.unsupported, "style.css")
        for name, value in self.style_overrides.get(id(element), {}).items():
            style.values[name] = value
        if (style.get("position", "").strip() in {"", "static"}
                and style.get("display", "").strip() not in {"flex", "inline-flex", "grid", "inline-grid"}):
            for child in element.children:
                if not isinstance(child, Element):
                    continue
                child_style = declared_style(child, rules, variables, self.width, [], "style.css")
                if (child_style.get("float", "").strip().lower() in {"left", "right"}
                        and child_style.get("position", "").strip() not in {"absolute", "fixed"}):
                    style.values["position"] = "relative"
                    break
        return self.ua_style(element, style)

    def place_float(self, flow: FloatFlow, child: Element, child_style: Style, side: str,
                    basis: float | None, available_height: float | None,
                    pads: tuple[float, float, float]) -> None:
        """Place a float at the top of its container's free space beside the content.

        The float becomes an absolute child.  Its top is the flow offset under the
        padding, and its side inset is the padding plus the floats already stacked on
        that side.  The engine adds the float's own margins.  Its margin box is recorded
        so that the text after it can wrap around it.
        """
        pad_top, pad_right, pad_left = pads
        origin = child_style.origins.get("float", ("style.css", child.line))
        margin_top, margin_right, margin_bottom, margin_left = margin_edges(child_style, basis)
        box_width = (parse_length(child_style.get("width", "").strip(), basis)
                     or intrinsic_width(child, child_style) or 0.0)
        box_height = parse_length(child_style.get("height", "").strip(), available_height)
        top = flow.edge + flow.margin if flow.known else 0.0
        if not flow.known:
            self.unsupported.append((origin[0], origin[1], f"float: {side}",
                                     "float follows content with no declared height; placed at the top of its container",
                                     "approximated"))
        stacked = max((inset + width for item_side, inset, width, bottom in flow.floats
                       if item_side == side and bottom > top), default=0.0)
        edge = pad_left if side == "left" else pad_right
        margin_side = margin_left if side == "left" else margin_right
        self.style_overrides[id(child)] = {
            "position": "absolute",
            "top": f"{pad_top + top + margin_top:.3f}px",
            side: f"{edge + stacked + margin_side:.3f}px",
        }
        if box_height is None:
            self.unsupported.append((origin[0], origin[1], f"float: {side}",
                                     "float has no declared height, so text does not wrap around it", "not wrapped"))
            return
        flow.floats.append((side, stacked, box_width + margin_left + margin_right,
                            top + margin_top + box_height + margin_bottom))

    def text_wrap_for(self, flow: FloatFlow, text_top: float) -> tuple[float, float, float, float] | None:
        """Left and right insets, each with its bottom, that wrap a text run at `text_top`."""
        if not flow.known or not flow.floats:
            return None
        left_inset = left_bottom = right_inset = right_bottom = 0.0
        for side, inset, width, bottom in flow.floats:
            if bottom <= text_top:
                continue
            if side == "left":
                left_inset = max(left_inset, inset + width)
                left_bottom = max(left_bottom, bottom - text_top)
            else:
                right_inset = max(right_inset, inset + width)
                right_bottom = max(right_bottom, bottom - text_top)
        if left_inset <= 0.0 and right_inset <= 0.0:
            return None
        return (left_inset, left_bottom, right_inset, right_bottom)

    def inline_flow_block(self, element: Element, style: Style, rules: list[Rule],
                          variables: dict[str, str]) -> bool:
        """True for a plain block whose content is inline: text, spans, links and line breaks.

        A browser lays that content out as one paragraph, so the converter draws it as a text block.
        A br starts a new line there, and the text wraps around a float beside the block. Any other
        child, such as a nested block, an image or a control, keeps the container's own layout."""
        if element.tag not in INLINE_FLOW_TAGS or style.get("display", "").strip() in LAYOUT_DISPLAYS:
            return False
        # Text with no inline element is drawn by the container's own text node, so it is not
        # this case.
        has_inline = False
        for child in element.children:
            if isinstance(child, str):
                continue
            if child.tag == "br":
                has_inline = True
                continue
            if child.tag not in INLINE_TEXT and child.tag != "a":
                return False
            if not inline_only(child):
                return False
            child_style = declared_style(child, rules, variables, self.width, [], "style.css")
            if child_style.get("float", "").strip().lower() in {"left", "right"}:
                return False
            if child_style.get("position", "").strip() in {"absolute", "fixed"}:
                return False
            if child_style.get("display", "").strip() not in {"", "inline"}:
                return False
            # A colour that a rule on another element sets under :hover or :active follows that
            # element, which a run cannot do. Such a child keeps its own text node and scope.
            for pseudo in (":hover", ":active"):
                if self.scoped_state_colour(child, rules, variables, pseudo)[0] is not None:
                    return False
            has_inline = True
        return has_inline

    def text_block_node(self, element: Element, key: str, style: Style, size: float, ink: int | None,
                        preserve: bool, rules: list[Rule], variables: dict[str, str], *,
                        width: float | None, available: float | None, item_shrink: float,
                        min_height: float, margins: tuple[float, float, float, float],
                        heading: bool = False, box: bool = False) -> str:
        """The node that draws a text block: one text node, or a column with a node for each line that a
        br ends. A block beside a float stays one node, so the engine wraps every line around the float.
        `box` marks a text inside a container that draws its own border and padding."""
        split = id(element) not in self.text_wraps
        runs = self.text_runs(element, style, size, preserve, rules, variables, split=split)
        if len(runs) > 1:
            line_nodes = []
            for line_index, (line, spans) in enumerate(runs):
                line_args = [f'"{self.escape(line)}"', f'key = "{key}-line-{line_index}"', f"size = {size:.1f}"]
                if ink is not None:
                    line_args.append(f"textColor = {self.color_literal(ink)}")
                if spans:
                    line_args.append(self.text_spans_arg(spans))
                self.add_text_style(line_args, style, size, item_shrink, min_height, box=box)
                line_nodes.append(f"text({', '.join(line_args)})")
            heading_arg = ', role = "heading"' if heading else ""
            return f'column(key = "{key}", gap = 0.0{heading_arg}, children = [{", ".join(line_nodes)}])'
        value, spans = runs[0]
        args = [f'"{self.escape(value)}"', f'key = "{key}"', f"size = {size:.1f}"]
        if ink is not None:
            args.append(f"textColor = {self.color_literal(ink)}")
        if spans:
            args.append(self.text_spans_arg(spans))
        block_width = width if width is not None else (None if box else first_length(style, "max-width"))
        if block_width is not None:
            args.append(f"width = {block_width:.1f}")
        self.add_text_style(args, style, size, item_shrink, min_height, box=box)
        self.add_hover_text(args, element, rules, variables)
        self.add_active_text(args, element, rules, variables)
        self.add_text_overflow(args, style, element, block_width if block_width is not None else available)
        if heading:
            args.append('role = "heading"')
        for label, edge in zip(("marginTop", "marginRight", "marginBottom", "marginLeft"), margins):
            if edge:
                args.append(f"{label} = {edge:.1f}")
        args.extend(self.text_wrap_args(element))
        return f"text({', '.join(args)})"

    def text_wrap_args(self, element: Element) -> list[str]:
        """The `wrapFloats` argument for a text run that sits beside a float."""
        wrap = self.text_wraps.get(id(element))
        if wrap is None:
            return []
        self.text_wrap_used.add(id(element))
        return [f"wrapFloats = [{', '.join(kes_double(value) for value in wrap)}]"]

    def font_family_for(self, family: str, weight: float, italic: bool) -> int:
        """The family number for a font-family list, for text of this weight and style. The first name
        with an @font-face file wins, else the first bundled face the list names; 0 is the default."""
        for raw in family.split(","):
            name = raw.strip().strip("\"'").strip().lower()
            faces = self.custom_faces.get(name)
            if faces:
                return KUI_FONT_FAMILY_CUSTOM + match_custom_face(faces, int(round(weight)), italic)
            index = _font_family_name_index(name)
            if index is not None:
                return index
        return 0

    def load_font_faces(self) -> None:
        """Copy each @font-face file into the output and give it a custom face slot. The generated app
        loads every slot with fontLoad; text then picks its face by family, weight and style."""
        for family, faces in self.font_faces.items():
            for face in faces:
                path = self.font_file(face)
                if path is None:
                    self.unsupported.append(("style.css", face.line, f"@font-face {family}",
                                             "no readable font file is listed; the bundled face is used",
                                             "approximated"))
                    continue
                if len(self.font_calls) >= KUI_FONT_SLOT_COUNT:
                    self.unsupported.append(("style.css", face.line, f"@font-face {family}",
                                             "only 23 font faces load; this one uses the bundled face",
                                             "approximated"))
                    continue
                slot = KUI_FONT_SLOT_FIRST + len(self.font_calls)
                italic = "true" if face.italic else "false"
                self.font_calls.append(f'fontLoad(app, {slot}, "{path}", {face.low}, {italic})')
                self.custom_faces.setdefault(family, []).append(CustomFace(face.low, face.high, face.italic, slot))
                if face.unicode_range:
                    self.unsupported.append(("style.css", face.line, f"@font-face {family} unicode-range",
                                             "every character uses this face; the unicode-range is not applied",
                                             "approximated"))

    def font_file(self, face: FontFace) -> str | None:
        """The output path, relative to the repository root like other assets, of the first listed file
        that is a font. The file is copied under the digest of its bytes."""
        for url in face.urls:
            source = (self.source / url.split("?")[0].split("#")[0]).resolve()
            if not source.is_file() or source.suffix.lower() not in FONT_FILE_SUFFIXES:
                continue
            data = source.read_bytes()
            dest = self.out / "assets" / "fonts" / (hashlib.sha1(data).hexdigest()[:10] + source.suffix.lower())
            dest.parent.mkdir(parents=True, exist_ok=True)
            if not dest.exists():
                dest.write_bytes(data)
            return os.path.relpath(dest, ROOT)
        return None

    def font_load_lines(self) -> str:
        """The generated app's statements that load the custom faces, in slot order."""
        return "".join(f"let _ := {call}?\n" for call in self.font_calls)

    def base_transform_args(self, plan: TransformPlan, element: Element, style: Style,
                            absolute: bool) -> list[str]:
        """The engine props for a base element's transform plan, reporting what it leaves out.

        A similarity plan sends its translate, rotate and scale as before. An absolutely
        positioned box sends its translate through left and top instead (see absolute_shift_args).
        A matrix plan sends one transformMatrix, which carries the translation as well."""
        if plan.kind == "none":
            return []
        if plan.kind == "unsupported":
            self.unsupported.append(("style.css", element.line, f"transform: {plan.source}", plan.reason, "ignored"))
            return []
        args: list[str] = []
        if plan.kind == "matrix":
            args.append(f"transformMatrix = {matrix_literal(plan.matrix)}")
            for note in plan.notes:
                self.approximations.append(("style.css", element.line, f"transform: {plan.source}", note,
                                            "approximated"))
        else:
            if not absolute and any(plan.offsets):
                args.append(f"offsetX = {plan.offsets[0]:.1f}")
                args.append(f"offsetY = {plan.offsets[1]:.1f}")
            if plan.scale != 1.0:
                args.append(f"visualScale = {plan.scale:.4f}")
            if plan.rotation:
                args.append(f"rotate = {math.degrees(plan.rotation):.6f}")
        axes = transform_origin_axes(style)
        if axes is not None:
            for token, (value, px) in zip(("X", "Y"), axes):
                if px:
                    args.append(f"transformOrigin{token}Px = {value:.1f}")
                elif value != 0.5:
                    args.append(f"transformOrigin{token} = {value:.4f}")
        return args

    def emit(self, element: Element, rules: list[Rule], variables: dict[str, str], depth: int,
             available: float | None = None, available_height: float | None = None,
             transform_own_filter: bool = True, push_own_filter: bool = True) -> str:
        saved_children = None
        container_style = self.element_style(element, rules, variables)
        self.report_uncovered_state_transitions(element, rules, variables, container_style)
        self.report_font_family(element, container_style)
        own_ops: list[FilterOp] = []
        if transform_own_filter:
            raw_filter = container_style.get("filter", "").strip()
            if raw_filter:
                own_ops, filter_issue = parse_filter_chain(raw_filter)
                if filter_issue is not None:
                    file, line = container_style.origins.get("filter", ("style.css", element.line))
                    self.unsupported.append((file, line, f"filter: {raw_filter}",
                                             filter_issue, "ignored"))
                    own_ops = []
        previous_filter = self.filter_chain
        if push_own_filter:
            # Own filter first: a nested filter is applied to the already
            # filtered child group, then the ancestor filter is applied.
            self.filter_chain = own_ops + previous_filter
        if container_style.get("display") in {"flex", "grid"}:
            ordered = []
            for index, child in enumerate(element.children):
                order = 0
                if isinstance(child, Element):
                    raw = declared_style(child, rules, variables, self.width, self.unsupported, "style.css").get("order", "").strip()
                    if re.fullmatch(r"-?[0-9]+", raw):
                        order = int(raw)
                ordered.append((order, index, child))
            if any(item[0] != 0 for item in ordered):
                saved_children = list(element.children)
                element.children = [item[2] for item in sorted(ordered, key=lambda item: (item[0], item[1]))]
                bump_style_epoch()
        try:
            code = self._emit(element, rules, variables, depth, available, available_height)
        finally:
            if push_own_filter:
                self.filter_chain = previous_filter
            if saved_children is not None:
                element.children = saved_children
                bump_style_epoch()
        self.report_text_colour_states(element, rules, variables, code)
        if getattr(element, "hover_scope_root", False) or getattr(element, "active_scope_root", False):
            named = self.with_scope_key(code, self.key(element))
            if named is None:
                entry = ("style.css", element.line, element.tag,
                         "a state scope ancestor that is not one builder call", "ignored")
                if entry not in self.unsupported:
                    self.unsupported.append(entry)
            else:
                code = named
        for attr, pseudo in (("hover_scope", ":hover"), ("active_scope", ":active")):
            if getattr(element, attr, "") and not getattr(element, f"{attr}_used", False):
                entry = ("style.css", element.line, element.tag,
                         f"a descendant {pseudo} target whose builder takes no {pseudo[1:]} argument",
                         "ignored")
                if entry not in self.unsupported:
                    self.unsupported.append(entry)
        if element.tag == "li":
            code = self.list_item_marker(element, rules, variables, code)
        if own_ops:
            # The child expressions already carry their own filters; applying
            # this element's filter to its whole expression filters its own
            # colours and every descendant exactly once, in group order.
            code = filter_code_colors(code, own_ops)
        if not code or not code.rstrip().endswith(")"):
            return code
        code = self.apply_clip_path(code, element, rules, variables)
        code = self.apply_backdrop_filter(code, element, rules, variables)
        code = self.apply_filter_layers(code, element, rules, variables)
        role = (element.attr("role") or self.ROLE_TAGS.get(element.tag, "")).strip().split()
        aria_label = element.attr("aria-label") or ""
        disabled_control = element.tag in {"button", "input"} and (
            "disabled" in element.attrs or (element.attr("aria-disabled") or "").lower() == "true")
        title_attr = element.attr("title") if element.tag != "img" else ""
        if not role and not aria_label and not disabled_control and not title_attr:
            return code
        body = code.rstrip()
        head = body
        if body.startswith(("box(", "row(", "column(", "scroll(")):
            cut = body.find("children =")
            if cut >= 0:
                head = body[:cut]
        extra = []
        if role and "role =" not in head:
            extra.append(f'role = "{self.escape(role[0])}"')
        # A button builder takes its visible text as the positional `label`, so an
        # aria-label cannot also be passed there.
        if aria_label and "label =" not in head and not body.startswith("button("):
            extra.append(f'label = "{self.escape(aria_label)}"')
        title = element.attr("title") if element.tag != "img" else ""
        if title and "tooltip =" not in head:
            extra.append(f'tooltip = "{self.escape(title)}"')
        if disabled_control and "disabled =" not in head:
            extra.append("disabled = true")
        if not extra:
            return code
        return body[:-1] + ", " + ", ".join(extra) + ")" + ("\n" if code.endswith("\n") else "")

    def chevron(self, key: str, sides: dict[str, str], colour: int) -> str:
        """Return a chevron drawn from two outer borders of a square turned 45 degrees.

        The sides dict gives the width of each border as Kestrel source. Top and right make a chevron
        that points right; right and bottom make one that points down, and the other pairs follow the
        same rule. A shape needs no font, so the marker looks the same on every machine."""
        colour_lit = self.color_literal(colour)
        args = [f'key = "{key}"', "width = 7.0", "height = 7.0", "rotate = 45.0"]
        for side in ("Left", "Top", "Right", "Bottom"):
            args.append(f"borderSide{side} = {sides.get(side.lower(), '0.0')}")
            args.append(f"border{side}Color = {colour_lit}")
        return f"box({', '.join(args)})"

    def button_look(self, style: Style, label: str, size: float) -> list[str]:
        """Return the arguments that give an input button the look of a browser's default button.

        The page's own colours, size and radius win over the defaults. Without a width of its own,
        the button is as wide as its label and the padding around it."""
        fill = background(style, self.unsupported, "style.css", 0)
        ink = text_color(style)
        edge = parse_color(style.get("border-color", "")) or CONTROL_BORDER
        width = first_length(style, "width")
        if width is None:
            measured = text_width(label, size)
            width = (measured if measured is not None else 0.55 * size * len(label)) + 14.0
        height = first_length(style, "height") or round(size * 1.6125 * 2.0) / 2.0
        radius = first_length(style, "border-radius")
        return [f"fillColor = {self.color_literal(fill if fill is not None else 0xEFEFEFFF)}",
                f"textColor = {self.color_literal(ink if ink is not None else 0x000000FF)}",
                "borderWidth = 1.0", f"borderColor = {self.color_literal(edge)}",
                f"radius = {(radius if radius is not None else 2.0):.1f}",
                "paddingLeft = 6.0", "paddingRight = 6.0",
                f"width = {width:.1f}", f"height = {height:.1f}"]

    def emit_details(self, element: Element, rules: list[Rule], variables: dict[str, str], depth: int,
                     available: float | None, available_height: float | None) -> str:
        """Draw a details element with a working toggle.

        The summary is a row that opens and closes the body. The open flag is a Kestrel variable,
        so the body is generated once and drawn only while the flag is true. The element's own box
        comes from the normal emission, with the summary row and the body as its two children."""
        key = self.key(element)
        state = self.form_state(key, "detailsOpen", "Bool", "true" if "open" in element.attrs else "false")
        toggle = self.form_message(key, 0, f"{state} = !{state}")
        summary = next((child for child in element.children
                        if isinstance(child, Element) and child.tag == "summary"), None)
        heading = self.emit(summary, rules, variables, depth + 1, available) if summary is not None else ""
        if not heading:
            heading = f'text("Details", key = "{key}-title", size = 16.0)'
        summary_ink = text_color(self.element_style(summary, rules, variables)) if summary is not None else None
        # A closed body points its chevron right; an open one points it down.
        chevron = self.chevron(f"{key}-chevron",
                               {"top": f"if {state} then 0.0 else 1.5", "right": "1.5",
                                "bottom": f"if {state} then 1.5 else 0.0", "left": "0.0"},
                               summary_ink if summary_ink is not None else 0x8C8C8CFF)
        marker = (f'box(key = "{key}-marker", width = 12.0, height = 12.0, paddingLeft = 3.0, paddingTop = 3.0, '
                  f'children = [{chevron}])')
        head_code = (f'row(key = "{key}-summary", msg = {toggle}, role = "button", gap = 6.0, '
                     f'children = [{marker}, {heading}])')
        body: list[str] = []
        for position, child in enumerate(element.children):
            if child is summary:
                continue
            if isinstance(child, Element):
                code = self.emit(child, rules, variables, depth + 1, available, available_height)
            else:
                words = " ".join(child.split())
                code = (f'text("{self.escape(words)}", key = "{key}-text{position}", size = 16.0)'
                        if words else "")
            if code:
                body.append(code)
        body_code = f'column(key = "{key}-body", children = if {state} then [{", ".join(body)}] else [])'
        head = Element("form-code", {}, element.line, element)
        rest = Element("form-code", {}, element.line, element)
        self.pre_emitted[id(head)] = (head, head_code)
        self.pre_emitted[id(rest)] = (rest, body_code)
        saved = list(element.children)
        element.children = [head, rest]
        element.attrs["data-form-details"] = "1"
        bump_style_epoch()
        try:
            return self.emit(element, rules, variables, depth, available, available_height)
        finally:
            element.children = saved
            element.attrs.pop("data-form-details", None)
            bump_style_epoch()

    def control_look(self, style: Style) -> tuple[float, int, int]:
        """Return the side length, accent colour and border colour of a checkbox or radio button."""
        size = first_length(style, "width", "height") or 13.0
        accent = parse_color(style.get("accent-color", "")) or CONTROL_ACCENT
        border = parse_color(style.get("border-color", "")) or CONTROL_BORDER
        return size, accent, border

    def radio_group(self, element: Element) -> list[Element]:
        """Return the radio buttons that share this button's name, in document order."""
        name = element.attr("name") or ""
        if not name:
            return [element]
        if self.radio_groups is None:
            self.radio_groups = {}
            root = getattr(self, "body", None)
            for node in (self.walk(root) if root is not None else ()):
                if node.tag == "input" and (node.attr("type") or "").lower() == "radio" and node.attr("name"):
                    self.radio_groups.setdefault(node.attr("name"), []).append(node)
        return self.radio_groups.get(name, [element])

    def check_mark(self, element: Element, rules: list[Rule], variables: dict[str, str]) -> tuple[str, int, str]:
        """Return the box of a checkbox or radio button, its click message and its ARIA role.

        The box takes its size, border and accent colour from the page's CSS. Its look follows a
        Kestrel variable: a checkbox shows a mark while it is on, and a radio button shows a dot on
        the chosen button of its group. A disabled control has no click message."""
        style = self.element_style(element, rules, variables)
        key = self.key(element)
        size, accent, border = self.control_look(style)
        accent_lit = self.color_literal(accent)
        border_lit = self.color_literal(border)
        paper_lit = self.color_literal(CONTROL_PAPER)
        disabled = "disabled" in element.attrs
        if (element.attr("type") or "").lower() == "checkbox":
            state = self.form_state(key, "checked", "Bool", "true" if "checked" in element.attrs else "false")
            message = 0 if disabled else self.form_message(key, 0, f"{state} = !{state}")
            mark = f'text("{CHECK_MARK}", key = "{key}-mark", size = {size * 0.85:.1f}, textColor = 0xFFFFFFFF)'
            box = (f'box(key = "{key}-box", width = {size:.1f}, height = {size:.1f}, radius = 2.0, '
                   f'borderWidth = 1.0, borderColor = if {state} then {accent_lit} else {border_lit}, '
                   f'fillColor = if {state} then {accent_lit} else {paper_lit}, '
                   f'children = if {state} then [{mark}] else [])')
            return box, message, "checkbox"
        group = self.radio_group(element)
        position = next(index for index, member in enumerate(group) if member is element)
        chosen = next((index for index, member in enumerate(group) if "checked" in member.attrs), -1)
        name = element.attr("name") or ""
        state = self.form_state(f"radio:{name}" if name else f"radio:{key}", "radioGroup", "Int", str(chosen))
        message = 0 if disabled else self.form_message(key, 0, f"{state} = {position}")
        dot = size * 0.5
        box = (f'box(key = "{key}-box", width = {size:.1f}, height = {size:.1f}, radius = {size * 0.5:.1f}, '
               f'borderWidth = 1.0, borderColor = {border_lit}, fillColor = {paper_lit}, '
               f'children = if {state} == {position} then [box(key = "{key}-dot", width = {dot:.1f}, '
               f'height = {dot:.1f}, radius = {dot * 0.5:.1f}, fillColor = {accent_lit})] else [])')
        return box, message, "radio"

    def emit_check_control(self, element: Element, rules: list[Rule], variables: dict[str, str]) -> str:
        """Draw a checkbox or radio button that stands alone: its box, with the aria-label as its name."""
        box, message, role = self.check_mark(element, rules, variables)
        key = self.key(element)
        args = [f'key = "{key}"', f"msg = {message}", f'role = "{role}"', "gap = 8.0"]
        label = " ".join((element.attr("aria-label") or "").split())
        if label:
            args.append(f'label = "{self.escape(label)}"')
        return f"row({', '.join(args)}, children = [{box}])"

    def wrapped_control(self, label: Element) -> Element | None:
        """Return the checkbox or radio button that a label wraps, when the label holds nothing else
        but that control and text. Any other element in the label leaves it to the normal path."""
        control = None
        for child in label.children:
            if not isinstance(child, Element):
                continue
            if (child.tag == "input" and (child.attr("type") or "").lower() in {"checkbox", "radio"}
                    and control is None):
                control = child
            elif child.tag not in INLINE_TEXT:
                return None
        return control

    def emit_label_control(self, label: Element, control: Element, rules: list[Rule],
                           variables: dict[str, str]) -> str:
        """Draw a label that wraps a checkbox or radio button as one row: the box, then the label's text.

        A click on either part sends the control's message, as a click on a label does in a browser."""
        box, message, role = self.check_mark(control, rules, variables)
        key = self.key(label)
        style = self.element_style(label, rules, variables)
        size = first_length(style, "font-size") or 16.0
        children = [box]
        value = self.text_transform(" ".join(descendant_text(label).split()), style)
        if value:
            args = [f'"{self.escape(value)}"', f'key = "{key}-text"', f"size = {size:.1f}"]
            ink = text_color(style)
            if ink is not None:
                args.append(f"textColor = {self.color_literal(ink)}")
            self.add_text_style(args, style, size)
            children.append(f"text({', '.join(args)})")
        return (f'row(key = "{key}", msg = {message}, role = "{role}", gap = 8.0, '
                f'children = [{", ".join(children)}])')

    def emit_select(self, element: Element, rules: list[Rule], variables: dict[str, str]) -> str:
        """Draw a select as a combobox row that shows the chosen option.

        While the combobox is open, its options are listed under it. The chosen label and the open
        flag are Kestrel variables, and a click on an option stores its label and closes the list.
        A browser lays the list over the content below it; this list pushes that content down."""
        key = self.key(element)
        style = self.element_style(element, rules, variables)
        options: list[Element] = []

        def collect(node: Element) -> None:
            for child in node.children:
                if isinstance(child, Element):
                    if child.tag == "option":
                        options.append(child)
                    elif child.tag == "optgroup":
                        collect(child)

        collect(element)
        if not options:
            self.unsupported.append(("index.html", element.line, "<select>",
                                     "the select has no options; nothing is drawn", "skipped"))
            return ""
        labels = [" ".join(descendant_text(option).split()) or (option.attr("value") or "") for option in options]
        chosen = next((index for index, option in enumerate(options) if "selected" in option.attrs), 0)
        disabled = "disabled" in element.attrs
        size = first_length(style, "font-size") or 13.3333
        ink = text_color(style)
        ink_lit = self.color_literal(ink if ink is not None else 0x000000FF)
        fill = background(style, self.unsupported, "style.css", element.line)
        fill_lit = self.color_literal(fill if fill is not None else CONTROL_PAPER)
        border_lit = self.color_literal(parse_color(style.get("border-color", "")) or CONTROL_BORDER)
        radius = first_length(style, "border-radius") or 0.0
        widest = max(text_width(label, size) or 0.0 for label in labels)
        height = first_length(style, "height") or round(size * 1.6125 * 2.0) / 2.0
        width = first_length(style, "width") or round(widest + size * 2.5 + 14.0, 1)
        value = self.form_state(key, "selectValue", "String", f'"{self.escape(labels[chosen])}"')
        opened = self.form_state(key, "selectOpen", "Bool", "false")
        toggle = 0 if disabled else self.form_message(key, 0, f"{opened} = !{opened}")
        highlight_lit = self.color_literal(0xDBEAFEFF)
        option_rows: list[str] = []
        for position, label in enumerate(labels):
            literal = self.escape(label)
            message = 0 if disabled else self.form_message(
                key, position + 1, f'{value} = "{literal}"\n{opened} = false')
            picked = f'if {value} == "{literal}" then {highlight_lit} else {fill_lit}'
            option_rows.append(
                f'row(key = "{key}-option{position}", msg = {message}, role = "option", '
                f'height = {height:.1f}, paddingLeft = 6.0, paddingRight = 6.0, fillColor = {picked}, '
                f'children = [text("{literal}", key = "{key}-option-text{position}", '
                f'size = {size:.1f}, textColor = {ink_lit})])')
        # A closed select points its chevron down; an open one points it up.
        arrow_chevron = self.chevron(f"{key}-chevron",
                                     {"top": f"if {opened} then 1.5 else 0.0", "left": f"if {opened} then 1.5 else 0.0",
                                      "bottom": f"if {opened} then 0.0 else 1.5", "right": f"if {opened} then 0.0 else 1.5"},
                                     ink if ink is not None else 0x000000FF)
        arrow = (f'box(key = "{key}-arrow", width = 12.0, height = 12.0, paddingLeft = 3.0, paddingTop = 3.0, '
                 f'children = [{arrow_chevron}])')
        combo = (f'row(key = "{key}", msg = {toggle}, role = "combobox", width = {width:.1f}, '
                 f'height = {height:.1f}, fillColor = {fill_lit}, borderWidth = 1.0, '
                 f'borderColor = {border_lit}, radius = {radius:.1f}, paddingLeft = 6.0, '
                 f'paddingRight = 6.0, gap = 6.0, children = ['
                 f'text({value}, key = "{key}-value", size = {size:.1f}, textColor = {ink_lit}), '
                 f'box(key = "{key}-gap", grow = 1.0, minWidth = 0.0), {arrow}])')
        listing = (f'column(key = "{key}-options", width = {width:.1f}, fillColor = {fill_lit}, '
                   f'borderWidth = if {opened} then 1.0 else 0.0, borderColor = {border_lit}, '
                   f'children = if {opened} then [{", ".join(option_rows)}] else [])')
        return f'column(key = "{key}-select", width = {width:.1f}, children = [{combo}, {listing}])'

    def emit_input_button(self, element: Element, rules: list[Rule], variables: dict[str, str],
                          input_type: str) -> str:
        """Draw an input of type submit, reset or button as a button that shows its value.

        The converted page never submits or resets a form, so those buttons draw and do nothing. A
        live page gives the button a click message, as a <button> element gets one."""
        key = self.key(element)
        style = self.element_style(element, rules, variables)
        size = first_length(style, "font-size") or 13.3333
        label = element.attr("value") or {"submit": "Submit", "reset": "Reset"}.get(input_type, "")
        message = 0
        if self.live:
            self.live_next_message += 1
            message = self.live_next_message
            self.live_messages.append((message, key))
        reason = ("the form is not submitted or reset; the button draws and does nothing"
                  if input_type in {"submit", "reset"} else
                  "no script runs for this button in the converted page; it draws and does nothing")
        self.unsupported.append(("index.html", element.line, f'<input type="{input_type}">', reason, "inert"))
        args = [f'"{self.escape(label)}"', f"msg = {message}", f'key = "{key}"', f"fontSize = {size:.1f}"]
        args.extend(self.button_look(style, label, size))
        args.extend(focus_visual_args(element, rules, variables, self.unsupported))
        return f"button({', '.join(args)})"

    def is_flow_atom(self, child: "Element | str", rules: list[Rule], variables: dict[str, str]) -> bool:
        """True for a control, an image or an inline-level box: each draws as one piece inside a line of
        text. A hidden input draws nothing. A box that floats or sits out of the flow is not inline, and
        neither is one the page shows as a block. A control or image with no display set is inline, as in
        a browser."""
        if not isinstance(child, Element):
            return False
        if child.tag == "input" and (child.attr("type") or "").lower() == "hidden":
            return False
        style = declared_style(child, rules, variables, self.width, self.unsupported, "style.css")
        if style.get("float", "").strip().lower() in {"left", "right"}:
            return False
        if style.get("position", "").strip().lower() in {"absolute", "fixed"}:
            return False
        display = style.values.get("display", "").strip().lower()
        if child.tag in ATOMIC_INLINE_TAGS and display in {"", "inline"}:
            return True
        return display in ATOMIC_INLINE_DISPLAYS

    def is_run_atom(self, child: "Element | str", rules: list[Rule], variables: dict[str, str]) -> bool:
        """True for a piece that a line holds as one box of its own: a control, an image, an inline box or a
        link. A link keeps its own row, which carries its message and role, so it is not drawn as text."""
        if self.is_flow_atom(child, rules, variables):
            return True
        if not isinstance(child, Element) or child.tag != "a" or not inline_only(child):
            return False
        if self.is_state_scope(child, rules):
            return False
        style = declared_style(child, rules, variables, self.width, [], "style.css")
        if style.get("float", "").strip().lower() in {"left", "right"}:
            return False
        if style.get("position", "").strip().lower() in {"absolute", "fixed"}:
            return False
        return style.values.get("display", "").strip().lower() in {"", "inline"}

    def is_state_scope(self, child: Element, rules: list[Rule]) -> bool:
        """True when a rule styles other elements while this one is hovered or pressed. Those elements follow
        this one by its node key, so it keeps its own node."""
        for rule in rules:
            for pseudo in (":hover", ":active"):
                if pseudo not in rule.selector or rule.media_max is not None:
                    continue
                split = hover_scope_split(rule.selector, pseudo)
                if split is not None and selector_matches(child, split[0]):
                    return True
        return False

    def is_inline_member(self, child: "Element | str", rules: list[Rule], variables: dict[str, str]) -> bool:
        """True for content that a browser lays out in a line of text: text, a line break, a control, an
        image or an inline box, and an inline text element with no control or box inside it. A script or a
        style draws nothing and does not end a line."""
        if isinstance(child, str) or child.tag in {"br", "script", "style"}:
            return True
        if self.is_run_atom(child, rules, variables):
            return True
        if child.tag == "input" and (child.attr("type") or "").lower() == "hidden":
            return True
        if child.tag not in RUN_CONTAINERS or not inline_only(child) or self.is_state_scope(child, rules):
            return False
        style = declared_style(child, rules, variables, self.width, [], "style.css")
        if style.get("float", "").strip().lower() in {"left", "right"}:
            return False
        if style.get("position", "").strip().lower() in {"absolute", "fixed"}:
            return False
        if style.values.get("display", "").strip().lower() not in {"", "inline"}:
            return False
        # A colour that a rule on another element sets under :hover or :active follows that element,
        # which a run cannot do. Such a child keeps its own text node and scope.
        return all(self.scoped_state_colour(child, rules, variables, pseudo)[0] is None
                   for pseudo in (":hover", ":active"))

    def has_flow_content(self, element: Element, rules: list[Rule], variables: dict[str, str]) -> bool:
        """True when a block holds a control, an image or an inline-level box, and nothing that would need
        a block of its own."""
        if not any(self.is_flow_atom(child, rules, variables) for child in element.children):
            return False
        return all(self.is_inline_member(child, rules, variables) for child in element.children)

    def group_inline_children(self, element: Element, rules: list[Rule], variables: dict[str, str],
                              block_flow: bool) -> list:
        """The content of a container in document order, with each run of inline content between two block
        children as one InlineRun. A block lays out its inline content in lines, so its consecutive inline
        children share one run. A flex or column container lays out each child as an item, so only text
        joins a run there."""
        grouped: list = []
        run: list = []
        for child in element.children:
            if isinstance(child, Element) and child.tag in {"script", "style"}:
                continue
            inline = self.is_inline_member(child, rules, variables) if block_flow else isinstance(child, str)
            if inline:
                run.append(child)
                continue
            if run:
                grouped.append(InlineRun(run))
                run = []
            grouped.append(child)
        if run:
            grouped.append(InlineRun(run))
        return grouped

    def inline_run_nodes(self, element: Element, items: list, rules: list[Rule], variables: dict[str, str],
                         depth: int, available: float | None, style: Style, size: float, ink: int | None,
                         key: str, preserve: bool, shrink: float) -> list[str]:
        """The nodes of one line of inline content, in order: each run of text becomes a text node and each
        atom its own node. A run of spaces draws nothing, except as a gap between two atoms. A space beside
        an atom stays as a no-break space, because a row would otherwise drop it."""
        parts: list[tuple[str, object]] = []
        run: list[Element | str] = []
        for child in items:
            if isinstance(child, Element) and child.tag in {"script", "style"}:
                continue
            if self.is_run_atom(child, rules, variables):
                if run:
                    parts.append(("run", run))
                    run = []
                parts.append(("atom", child))
            else:
                run.append(child)
        if run:
            parts.append(("run", run))
        nodes: list[str] = []
        for index, (kind, value) in enumerate(parts):
            if kind == "atom":
                node = self.emit(value, rules, variables, depth + 1, available)
                if node:
                    nodes.append(node)
                continue
            raw = "".join(item if isinstance(item, str) else descendant_text(item) for item in value)
            if not raw.strip():
                if 0 < index < len(parts) - 1:
                    nodes.append(f'box(key = "{key}-space{index}", width = {size * 0.3:.1f}, height = 1.0)')
                continue
            holder = Element("span", {}, element.line, element)
            holder.children = list(value)
            text_value, spans = self.text_runs(holder, style, size, preserve, rules, variables, split=False)[0]
            if raw[:1].isspace() and index > 0:
                text_value = "\u00a0" + text_value
            if raw[-1:].isspace() and index < len(parts) - 1:
                text_value = text_value + "\u00a0"
            args = [f'"{self.escape(text_value)}"', f'key = "{key}-run{index}"', f"size = {size:.1f}"]
            if ink is not None:
                args.append(f"textColor = {self.color_literal(ink)}")
            if spans:
                args.append(self.text_spans_arg(spans))
            self.add_text_style(args, style, size, shrink)
            nodes.append(f"text({', '.join(args)})")
        return nodes

    def inline_row(self, key: str, nodes: list[str], extra: list[str] | tuple = ()) -> str:
        """A row that wraps its pieces in order, as a line of text does."""
        args = [f'key = "{key}"', "flexWrap = 1", "align = 2", "gap = 0.0", *extra]
        return f"row({', '.join(args)}, children = [{', '.join(nodes)}])"

    def inline_lines(self, element: Element, items: list, rules: list[Rule], variables: dict[str, str],
                     depth: int, available: float | None, style: Style, size: float, ink: int | None,
                     key: str, preserve: bool) -> list[str]:
        """The nodes that draw inline content, one for each line that a br ends. A line with a control, an
        image or an inline box is a row that wraps; any other line is a text node. A line between two breaks
        with nothing in it keeps the height of a line of text, as a paragraph does."""
        lines = split_at_breaks(items)
        nodes: list[str] = []
        for index, line in enumerate(lines):
            line_key = key if len(lines) == 1 else f"{key}-line{index}"
            if any(self.is_run_atom(item, rules, variables) for item in line):
                parts = self.inline_run_nodes(element, line, rules, variables, depth, available, style, size,
                                              ink, line_key, preserve, 1.0)
                if parts:
                    nodes.append(self.inline_row(line_key, parts))
                continue
            texts = self.inline_run_nodes(element, line, rules, variables, depth, available, style, size,
                                          ink, line_key, preserve, 0.0)
            if texts:
                nodes.extend(texts)
            elif len(lines) > 1:
                args = ['""', f'key = "{line_key}"', f"size = {size:.1f}"]
                if ink is not None:
                    args.append(f"textColor = {self.color_literal(ink)}")
                self.add_text_style(args, style, size)
                nodes.append(f"text({', '.join(args)})")
        return nodes

    def emit_inline_flow(self, element: Element, rules: list[Rule], variables: dict[str, str], depth: int,
                         available: float | None, style: Style, size: float, ink: int | None, key: str,
                         preserve: bool, extra: list[str]) -> str:
        """Draw the content of a block that holds controls, images or inline-level boxes as one row that
        wraps, in document order. A br ends a row there, so the rows stack in a column. The caller draws
        the block's own box around the row.

        Each run of text becomes a text node and each atom its own node, so it sits where it is in the
        sentence."""
        items = element.children
        lines = split_at_breaks(items)
        if len(lines) <= 1:
            parts = self.inline_run_nodes(element, lines[0] if lines else [], rules, variables, depth,
                                          available, style, size, ink, key, preserve, 1.0)
            return self.inline_row(key, parts, extra)
        nodes = self.inline_lines(element, items, rules, variables, depth, available, style, size, ink,
                                  key, preserve)
        args = [f'key = "{key}"', *extra]
        return f"column({', '.join(args)}, children = [{', '.join(nodes)}])"

    def report_flow_box(self, element: Element, style: Style) -> None:
        """A paragraph or heading drawn as one row of controls has no box of its own, so its padding,
        background and border are not drawn, and the report says so."""
        boxed = [name for name in ("padding", "background", "background-color", "border")
                 if style.get(name, "").strip() not in {"", "none", "0", "0px"}]
        if boxed:
            entry = ("index.html", element.line, f"<{element.tag}> with controls",
                     "the padding, background and border of the text block are not drawn around its controls",
                     "approximated")
            if entry not in self.approximations:
                self.approximations.append(entry)

    def emit_range(self, element: Element, rules: list[Rule], variables: dict[str, str]) -> str:
        """Draw a range input as a slider: a thumb on a track, with its value kept in a SliderBinding.

        The binding reads each pointer and key event itself, so the event loop only passes every
        event to it. The value snaps to the step, and the thumb's centre keeps the browser's inset
        from each end of the track. A disabled slider is drawn at its value and takes no input."""
        style = self.element_style(element, rules, variables)
        key = self.key(element)
        low = html_number(element.attr("min"))
        low = 0.0 if low is None else low
        high = html_number(element.attr("max"))
        high = 100.0 if high is None else max(high, low)
        span = high - low
        step_text = (element.attr("step") or "").strip().lower()
        notches = 0.0
        if step_text != "any" and span > 0.0:
            step = html_number(step_text)
            notches = span / (step if step is not None and step > 0.0 else 1.0)
        value = html_number(element.attr("value"))
        value = low + span / 2.0 if value is None else value
        fraction = min(1.0, max(0.0, (value - low) / span)) if span > 0.0 else 0.0
        if notches > 0.0:
            fraction = min(math.floor(fraction * notches + 0.5), math.floor(notches)) / notches
        if element.attr("list"):
            entry = ("index.html", element.line, '<input type="range" list>',
                     "the tick marks of the datalist are not drawn", "approximated")
            if entry not in self.approximations:
                self.approximations.append(entry)
        _, accent, border = self.control_look(style)
        width = first_length(style, "width") or RANGE_WIDTH
        label = " ".join((element.attr("aria-label") or "").split())
        label_arg = f', label = "{self.escape(label)}"' if label else ""
        paper = self.color_literal(CONTROL_PAPER)
        border_lit = self.color_literal(border)
        track = self.color_literal(CONTROL_TRACK)
        if "disabled" in element.attrs:
            return self.range_track(key, width, f"{fraction:.4f}", f"{1.0 - fraction:.4f}",
                                    self.color_literal(CONTROL_DISABLED), border_lit, paper, track,
                                    0, label_arg, disabled=True)
        state = self.form_state(
            key, "slider", "SliderBinding",
            f'SliderBinding("{self.escape(key)}", "{self.escape(label)}", value = {fraction:.6f}, '
            f'notches = {notches:.6f}, inset = {RANGE_THUMB * 0.5:.1f})')
        self.form_events.setdefault(state, f"let _ := {state}.applyEvent(app, 0)?")
        return self.range_track(key, width, f"{state}.value()", f"1.0 - {state}.value()",
                                self.color_literal(accent), border_lit, paper, track,
                                self.focus_message(key), label_arg, disabled=False)

    def range_track(self, key: str, width: float, fill_grow: str, rest_grow: str, accent: str,
                    border: str, paper: str, track: str, message: int, label_arg: str,
                    disabled: bool) -> str:
        """Return the row of one range input: a rail holding the fill, the thumb, then the rest.

        The thumb takes RANGE_THUMB of the rail and the fill and the rest share what is left in the
        ratio of the value, so the thumb's centre sits RANGE_THUMB / 2 in from each end. The rail's
        key is what the binding reads to find the track under the pointer."""
        bar = RANGE_BAR
        thumb = RANGE_THUMB
        disabled_arg = ", disabled = true" if disabled else ""
        return (f'row(key = "{key}", msg = {message}, role = "slider"{label_arg}, width = {width:.1f}, '
                f'height = {thumb:.1f}{disabled_arg}, children = ['
                f'row(key = "{key}-rail", grow = 1.0, minWidth = 0.0, height = {thumb:.1f}, align = 2, '
                f'gap = 0.0, children = ['
                f'box(key = "{key}-fill", grow = {fill_grow}, height = {bar:.1f}, radius = {bar * 0.5:.1f}, '
                f'fillColor = {accent}), '
                f'box(key = "{key}-thumb", width = {thumb:.1f}, height = {thumb:.1f}, radius = {thumb * 0.5:.1f}, '
                f'borderWidth = 1.0, borderColor = {border}, fillColor = {paper}), '
                f'box(key = "{key}-rest", grow = {rest_grow}, height = {bar:.1f}, radius = {bar * 0.5:.1f}, '
                f'fillColor = {track})])])')

    def emit_input_stub(self, element: Element, rules: list[Rule], variables: dict[str, str],
                        input_type: str) -> str:
        """Draw an input of type color or file. Neither has a native dialog yet, so each is drawn and does nothing.

        A colour input shows its value as a swatch. A file input shows the browser's button and status text."""
        key = self.key(element)
        style = self.element_style(element, rules, variables)
        size = first_length(style, "font-size") or 13.3333
        if input_type == "color":
            colour = parse_color((element.attr("value") or "#000000").strip()) or 0x000000FF
            width = first_length(style, "width") or 44.0
            height = first_length(style, "height") or 23.0
            self.unsupported.append(("index.html", element.line, '<input type="color">',
                                     "the colour picker is not available; the swatch shows the value and does not change",
                                     "inert"))
            return (f'box(key = "{key}", width = {width:.1f}, height = {height:.1f}, radius = 2.0, '
                    f'borderWidth = 1.0, borderColor = {self.color_literal(CONTROL_BORDER)}, '
                    f'fillColor = {self.color_literal(colour)})')
        self.unsupported.append(("index.html", element.line, '<input type="file">',
                                 "no file picker yet; the control is drawn and does nothing", "inert"))
        look = ", ".join(self.button_look(style, "Choose file", size))
        return (f'row(key = "{key}", gap = 8.0, children = ['
                f'button("Choose file", msg = 0, key = "{key}-button", fontSize = {size:.1f}, {look}), '
                f'text("No file chosen", key = "{key}-status", size = {size:.1f})])')

    def _emit(self, element: Element, rules: list[Rule], variables: dict[str, str], depth: int,
              available: float | None = None, available_height: float | None = None) -> str:
        pending = self.pre_emitted.get(id(element))
        if pending is not None and pending[0] is element:
            return pending[1]
        self.tags.add(element.tag)
        if "hidden" in element.attrs:
            return ""
        if element.tag == "template" or (element.tag == "dialog" and "open" not in element.attrs):
            # Template content is inert, and a closed dialog is not rendered, as in browsers.
            return ""
        if element.tag == "details" and "data-form-details" not in element.attrs:
            return self.emit_details(element, rules, variables, depth, available, available_height)
        if element.tag in {"defs", "symbol", "path", "circle", "rect", "line", "polyline", "polygon", "use"}:
            return ""
        if "data-pseudo" not in element.attrs and "data-pseudo-host" not in element.attrs:
            before = make_pseudo_element(element, rules, variables, "::before", self.unsupported)
            after = make_pseudo_element(element, rules, variables, "::after", self.unsupported)
            if before is not None or after is not None:
                saved = list(element.children)
                element.children = ([before] if before is not None else []) + saved + ([after] if after is not None else [])
                element.attrs["data-pseudo-host"] = "1"
                bump_style_epoch()
                try:
                    # The filter is already active for this element; the
                    # recursive call must not apply it a second time.
                    return self.emit(element, rules, variables, depth, available, available_height,
                                     transform_own_filter=False, push_own_filter=False)
                finally:
                    element.children = saved
                    element.attrs.pop("data-pseudo-host", None)
                    bump_style_epoch()
        style = self.element_style(element, rules, variables)
        disabled_control = element.tag in {"button", "input"} and (
            "disabled" in element.attrs or (element.attr("aria-disabled") or "").lower() == "true")
        if disabled_control:
            disabled_style = state_style(element, rules, variables, ":disabled", self.unsupported)
            for name, value in disabled_style.values.items():
                style.values[name] = value
                style.origins[name] = disabled_style.origins.get(name, ("style.css", element.line))
        margin_override = self.margin_overrides.get(id(element))
        if margin_override is not None:
            top, right, bottom, left = margin_override
            # The collapsed margins replace the declared longhands too: box_side_edges lets a
            # longhand win over the shorthand, so the shorthand alone would lose to them.
            for side, value in zip(BOX_SIDES, margin_override):
                style.values[f"margin-{side}"] = f"{value:.4g}px"
            style.values["margin"] = f"{top:.4g}px {right:.4g}px {bottom:.4g}px {left:.4g}px"
        if element.tag != "svg" and style.get("height", "").strip() in {"100dvh", "100vh", "100%"}:
            # A percentage height is a share of the containing block, so inside a parent with a
            # definite height it resolves against that parent's content height. Viewport units,
            # the root and children of auto-height parents keep the viewport basis.
            height_basis: float | None = float(self.height)
            if style.get("height", "").strip() == "100%" and isinstance(element.parent, Element) \
                    and element.parent.tag not in {"html", "body"}:
                parent_style = declared_style(element.parent, rules, variables, self.width,
                                              self.unsupported, "style.css")
                parent_height = first_length(parent_style, "height")
                if parent_height is not None:
                    parent_border_box = (element.parent.tag in FORM_BORDER_BOX or
                                         parent_style.get("box-sizing", "").strip() == "border-box")
                    if parent_border_box:
                        pad_top, _, pad_bottom, _ = box_edges(parent_style, "padding")
                        uniform_border = border(parent_style, self.unsupported, "style.css",
                                                element.parent.line)[0] or 0.0
                        bord_top = border_side(parent_style, "top") or uniform_border
                        bord_bottom = border_side(parent_style, "bottom") or uniform_border
                        parent_height -= pad_top + pad_bottom + bord_top + bord_bottom
                    height_basis = max(parent_height, 0.0)
            style.values["height"] = f"{height_basis:g}px"
        self.node_styles[id(element)] = style
        if element.tag == "svg":
            # A sprite library made only of definitions is hidden. One with drawn or <use> content is kept,
            # and a library hidden by its class name is reported when it has drawn content.
            definitions_only = all(not isinstance(child, Element) or child.tag.lower() in SVG_DEFINITION_TAGS
                                   for child in element.children)
            has_symbols = any(isinstance(child, Element) and child.tag.lower() == "symbol"
                              for child in element.children)
            icon_library = "icon-library" in (element.attr("class") or "") or "icons" in element.classes()
            if icon_library or (has_symbols and definitions_only):
                if not definitions_only:
                    self.unsupported.append(("index.html", element.line, "<svg class=icons>",
                                             "hidden icon library svg has drawn content", "hidden"))
                return ""
            ink = text_color(style) or (text_color(declared_style(element.parent, rules, variables, self.width, self.unsupported, "style.css")) if element.parent else None)
            color = f"#{((ink or 0x242424FF) >> 24) & 0xFF:02x}{((ink or 0x242424FF) >> 16) & 0xFF:02x}{((ink or 0x242424FF) >> 8) & 0xFF:02x}"
            parent_w = None
            parent_h = None
            if isinstance(element.parent, Element):
                parent_style = declared_style(element.parent, rules, variables, self.width, self.unsupported, "style.css")
                pw = first_length(parent_style, "width")
                ph = first_length(parent_style, "height")
                parent_height_raw = parent_style.get("height", "").strip()
                if ph is None and parent_height_raw.endswith("%"):
                    try:
                        ph = self.height * float(parent_height_raw[:-1]) / 100.0
                    except ValueError:
                        ph = None
                pl, pt, pr, pb = box_edges(parent_style, "padding")
                parent_border_width = border(parent_style, self.unsupported, "style.css", element.parent.line)[0] or 0.0
                bl = border_side(parent_style, "left") or parent_border_width
                bt = border_side(parent_style, "top") or parent_border_width
                br = border_side(parent_style, "right") or parent_border_width
                bb = border_side(parent_style, "bottom") or parent_border_width
                parent_border_box = (element.parent.tag in FORM_BORDER_BOX or
                                     parent_style.get("box-sizing", "").strip() == "border-box")
                if pw is not None:
                    parent_w = (max(pw - pl - pr - bl - br, 0.0)
                                if parent_border_box else max(pw, 0.0))
                if ph is not None:
                    parent_h = (max(ph - pt - pb - bt - bb, 0.0)
                                if parent_border_box else max(ph, 0.0))
            if parent_w is None and available:
                parent_w = available
            if parent_h is None and available_height:
                parent_h = available_height
            width_raw = style.get("width", "").strip()
            height_raw = style.get("height", "").strip()
            width = first_length(style, "width")
            height = first_length(style, "height")
            if width is None and width_raw and "calc(" in width_raw:
                width = parse_length(width_raw, parent_w)
            if height is None and height_raw and "calc(" in height_raw:
                height = parse_length(height_raw, parent_h)
            if width is None and width_raw.endswith("%") and parent_w:
                try: width = parent_w * float(width_raw[:-1]) / 100.0
                except ValueError: width = None
            if height is None and height_raw.endswith("%") and parent_h:
                try: height = parent_h * float(height_raw[:-1]) / 100.0
                except ValueError: height = None
            try:
                attr_w = float(element.attr("width").replace("px", "")) if element.attr("width") else None
            except ValueError:
                attr_w = None
            try:
                attr_h = float(element.attr("height").replace("px", "")) if element.attr("height") else None
            except ValueError:
                attr_h = None
            if attr_w is not None: width = attr_w
            if attr_h is not None: height = attr_h
            if width is None: width = attr_w or 19.0
            if height is None: height = attr_h or 19.0
            self.counter += 1
            key = self.key(element)
            dest_rel = Path("evidence/S2/generated") / self.source.name / "assets" / "icons" / f"{key}.svg"
            dest = ROOT / dest_rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            self.report_svg_gaps(element, "index.html", self.svg_symbols)
            dest.write_text(serialize_svg(element, color, self.svg_symbols, raster_scale=2.0,
                                          filter_ops=self.filter_chain or None),
                            encoding="utf-8")
            rel = os.path.relpath(dest, ROOT)
            hidden = (element.attr("aria-hidden") or "").lower() == "true"
            image_label = element.attr("aria-label") or element.attr("alt") or ""
            extra = ""
            if not hidden:
                extra = ', role = "image"' + (f', label = "{self.escape(image_label)}"' if image_label else "")
            opacity_parts: list[str] = []
            add_opacity_arg(opacity_parts, style)
            if opacity_parts:
                extra += ", " + ", ".join(opacity_parts)
            return f'image(key = "{key}", path = "{self.escape(rel)}", width = {width:.1f}, height = {height:.1f}, shrink = 0.0{extra})' 
        accepted = {"display", "flex-direction", "justify-content", "align-items", "gap", "width",
                    "height", "min-height", "padding", "padding-top", "padding-right", "padding-bottom",
                    "padding-left", "background", "background-color", "color", "border",
                    "border-width", "border-color", "border-radius", "font", "font-size", "font-weight", "line-height", "text-align", "white-space", "text-overflow",
                    "background-image", "background-position", "background-size", "background-repeat", "box-shadow", "opacity", "filter", "flex-grow", "flex-shrink", "flex", "flex-wrap", "flex-flow", "flex-basis", "order", "align-content", "min-width", "max-width", "max-height", "text-indent", "word-spacing", "border-style", "outline", "outline-offset", "outline-width", "outline-color", "outline-style",
                    "position", "left", "top", "right", "bottom", "grid-template-columns",
                    "grid-template", "grid-template-rows", "grid-auto-flow",
                    "outline", "outline-width", "outline-color", "outline-style", "outline-offset",
                    "scrollbar-color", "scrollbar-width",
                    "margin", "margin-top", "margin-right", "margin-bottom", "margin-left", "transform",
                    "box-sizing", "aspect-ratio", "align-self", "row-gap", "column-gap", "translate", "scale", "rotate",
                    "letter-spacing", "text-decoration", "text-decoration-color", "text-decoration-line",
                    "text-decoration-thickness", "text-underline-offset", "text-decoration-style",
                    "font-style", "font-family", "visibility", "place-items", "place-content", "place-self",
                    "justify-items", "justify-self", "overflow", "overflow-x", "overflow-y", "z-index", "cursor",
                    "object-fit", "object-position", "text-transform",
                    "border-left-width", "border-top-width", "border-right-width", "border-bottom-width",
                    "border-left-style", "border-top-style", "border-right-style", "border-bottom-style",
                    "border-left-color", "border-top-color", "border-right-color", "border-bottom-color",
                    "border-top-left-radius", "border-top-right-radius",
                    "border-bottom-left-radius", "border-bottom-right-radius",
                    "inset", "border-left", "border-top", "border-right", "border-bottom",
                    "transition", "transition-property", "transition-duration",
                    "transition-delay", "transition-timing-function",
                    "animation", "animation-name", "animation-duration", "animation-delay",
                    "animation-timing-function", "animation-iteration-count", "animation-direction",
                    "animation-fill-mode", "animation-play-state", "grid-column", "grid-row", "clip-path",
                    "float", "clear", "backdrop-filter", "backface-visibility"}
        if self.live:
            # The live loop starts these through nodeKeyframesTimed, so the
            # property report below belongs to animation_plan instead.
            accepted |= ANIMATION_PROPERTIES
        for name in style.values:
            if name == "text-shadow":
                file, line = style.origins.get(name, ("style.css", element.line))
                self.pending_text_shadows.append((file, line, style.get(name)))
            elif name not in accepted:
                file, line = style.origins.get(name, ("style.css", element.line))
                self.unsupported.append((file, line, f"{name}: {style.get(name)}", "property is outside the declared subset", "ignored"))
            self.properties.add(name)

        parent_style = declared_style(element.parent, rules, variables, self.width, self.unsupported, "style.css") if element.parent else Style()
        # Grid items in a multi-column cell model need to fill grow tracks,
        # but only when the item is stretched.  Growing a centered or explicitly
        # sized item would defeat justify-items.
        parent_basis = (self.layout_widths.get(id(element.parent))
                        if element.parent is not None else None)
        if parent_basis is None:
            parent_basis = first_length(parent_style, "width") or available
        parent_grid_columns = grid_column_count(parent_style, parent_basis) \
            if parent_style.get("display") == "grid" else 0
        grid_span = 1
        span_match = re.search(
            r"grid-column\s*:\s*(?:[^;]*?\b)?span\s+([0-9]+)", style.get("grid-column", ""))
        if span_match:
            grid_span = max(1, int(span_match.group(1)))
        justify_alignment = (style.get("justify-self", "").strip() or
                             parent_style.get("justify-items", "").strip())
        grid_item_stretch = (justify_alignment in {"", "normal", "stretch", "legacy"}
                             and style.get("width", "").strip() in {"", "auto"}
                             and "flex" not in style.values
                             and "flex-grow" not in style.values)
        item_grow = (float(grid_span) if grid_item_stretch and parent_grid_columns > 1
                     and style.get("position") not in {"absolute", "fixed"} else 0.0)
        item_shrink = flex_shrink(style) if parent_style.get("display") == "flex" else 0.0
        min_height = first_length(style, "min-height") or 0.0
        explicit_min_zero = style.get("min-height", "").strip() in {"0", "0px"}
        overflow = style.get("overflow-y") or style.get("overflow", "visible")
        if (parent_style.get("display") == "flex" and flex_direction(parent_style) == "column"
                and style.get("min-height", "auto") == "auto" and overflow in {"visible", "clip"}):
            min_height = -1.0
        if (element.parent and flex_direction(parent_style) == "column" and min_height <= 0 and
                style.get("height", "").strip() in {"", "auto"}):
            intrinsic = intrinsic_content_height(element, rules, variables, available, self.unsupported,
                                                 self.width)
            if intrinsic > 0:
                min_height = intrinsic
        # The engine root has the viewport's height. CSS body auto-height does
        # not constrain a column's main axis to that height.
        if (element.parent and element.parent.tag == "body" and
            flex_direction(parent_style) == "column" and not parent_style.get("height")):
            item_shrink = 0.0
        tag = element.tag
        whitespace = style.get("white-space", "normal")
        if whitespace not in WHITE_SPACE:
            file, line = style.origins.get("white-space", ("style.css", element.line))
            self.unsupported.append((file, line, f"white-space: {whitespace}", "unsupported white-space value", "normal"))
        preserve = whitespace in {"pre", "pre-wrap", "pre-line", "break-spaces"}
        key = self.key(element)
        self.live_styles[key] = style
        fill = background(style, self.unsupported, "style.css", element.line)
        ink = text_color(style)
        border_width, border_color = border(style, self.unsupported, "style.css", element.line)
        radius = radius_length(style, first_length(style, "width"), first_length(style, "height"))
        size = font_size(style, 16.0)
        if not element.children and not direct_text(element, False) and element.tag not in VOID_TAGS:
            empty_w = first_length(style, "width")
            empty_h = first_length(style, "height")
            height_raw = style.get("height", "").strip()
            if empty_h is None and height_raw and "calc(" in height_raw:
                empty_h = parse_length(height_raw, available_height if available_height is not None else self.height)
            if empty_h is None and height_raw.endswith("%"):
                basis = available_height
                if basis is None and isinstance(element.parent, Element):
                    parent_style = declared_style(element.parent, rules, variables, self.width,
                                                  self.unsupported, "style.css")
                    parent_h = first_length(parent_style, "height")
                    parent_height_raw = parent_style.get("height", "").strip()
                    if parent_h is None and parent_height_raw.endswith("%"):
                        try:
                            parent_h = self.height * float(parent_height_raw[:-1]) / 100.0
                        except ValueError:
                            parent_h = None
                    if parent_h is not None:
                        _, pt, _, pb = box_edges(parent_style, "padding")
                        _, bt, _, bb = box_edges(parent_style, "border")
                        basis = max(parent_h - pt - pb - bt - bb, 0.0)
                if basis is None:
                    basis = self.height
                try:
                    empty_h = basis * float(height_raw[:-1]) / 100.0
                except ValueError:
                    empty_h = None
            width_raw = style.get("width", "").strip()
            if empty_w is None and width_raw and "calc(" in width_raw:
                empty_w = parse_length(width_raw, available)
            if empty_w is None and width_raw.endswith("%"):
                basis = available
                if isinstance(element.parent, Element):
                    parent_style = declared_style(element.parent, rules, variables, self.width,
                                                  self.unsupported, "style.css")
                    parent_w = first_length(parent_style, "width")
                    parent_width_raw = parent_style.get("width", "").strip()
                    if parent_w is None and parent_width_raw.endswith("%"):
                        try:
                            parent_w = self.width * float(parent_width_raw[:-1]) / 100.0
                        except ValueError:
                            parent_w = None
                    if parent_w is not None:
                        parent_border_box = (element.parent.tag in FORM_BORDER_BOX or
                                             parent_style.get("box-sizing", "").strip() == "border-box")
                        if parent_border_box:
                            pl, _, pr, _ = box_edges(parent_style, "padding")
                            parent_border_width = border(parent_style, self.unsupported, "style.css",
                                                         element.parent.line)[0] or 0.0
                            bl = border_side(parent_style, "left") or parent_border_width
                            br = border_side(parent_style, "right") or parent_border_width
                            parent_w = max(parent_w - pl - pr - bl - br, 0.0)
                        basis = parent_w
                if basis:
                    try:
                        empty_w = basis * float(width_raw[:-1]) / 100.0
                    except ValueError:
                        empty_w = None
            ratio_value = aspect_ratio_value(style)
            if empty_h is None and empty_w is not None and ratio_value:
                empty_h = empty_w / ratio_value
            stretch_width, stretch_height = self.stretch_sizes.get(id(element), (None, None))
            if empty_w is None:
                empty_w = stretch_width
            if empty_h is None and not ratio_value:
                empty_h = stretch_height
            empty_fill = background(style, self.unsupported, "style.css", element.line)
            empty_radius = radius_length(style, empty_w, empty_h)
            percent_radius_value = None
            background_text = style.get("background-image") or style.get("background") or ""
            slash_percent, slash_issue = slash_percent_radius(style)
            border_width_value, _ = border(style, self.unsupported, "style.css", element.line)
            percent_path_allowed = border_width_value == 0 and outline_width_of(style) == 0
            if percent_path_allowed and slash_issue is not None:
                self.unsupported.append(("style.css", element.line,
                                         f"border-radius: {style.get('border-radius', '').strip()}",
                                         slash_issue, "scalar fallback"))
            # A percentage radius resolves against the box's current size, so a box that
            # resizes on hover keeps its proportions; a scalar radius stays fixed. Gradients
            # take the percentage only when the engine draws them natively.
            if percent_path_allowed and ((empty_fill is not None and "gradient(" not in background_text)
                                         or native_gradient_layer(style)):
                if slash_percent is not None:
                    if background_url(style) is None:
                        percent_radius_value = slash_percent
                        empty_radius = 0.0
                elif slash_issue is None:
                    percent_radius_value = percent_radius(style)
                    if percent_radius_value is not None:
                        empty_radius = 0.0
            background_style = style.get("background-image") or style.get("background") or ""
            if empty_w and empty_h and (empty_fill is not None or empty_radius or
                                        "gradient(" in background_style or
                                        background_url(style) is not None or
                                        border(style, self.unsupported, "style.css", element.line)[0]):
                empty_args = [f'key = "{key}"', f"width = {empty_w:.1f}", f"height = {empty_h:.1f}",
                              f"shrink = {kes_double(item_shrink)}"]
                grow, _, _ = flex_components(style)
                if grow or "flex-grow" in style.values or "flex" in style.values:
                    empty_args.append(f"grow = {grow:.1f}")
                basis = flex_basis_value(style, element, rules, variables, self.width,
                                         self.unsupported, available, available_height)
                if basis is not None:
                    empty_args.append(f"flexBasis = {basis:.1f}")
                if uses_content_box(tag, style):
                    empty_args.append("boxSizing = 1")
                empty_z = style.get("z-index", "").strip()
                if re.fullmatch(r"-?[0-9]+", empty_z):
                    empty_args.append(f"zIndex = {int(empty_z)}")
                if style.get("visibility", "").strip().lower() in {"hidden", "collapse"} or backface_turned_away(style):
                    empty_args.append("opacity = 0.00")
                else:
                    opacity_text = style.get("opacity", "").strip()
                    if opacity_text:
                        try:
                            opacity_value = float(opacity_text)
                        except ValueError:
                            opacity_value = 1.0
                        if opacity_value != 1.0:
                            empty_args.append(f"opacity = {opacity_value:.4f}")
                pad_top, pad_right, pad_bottom, pad_left = padding_edges(style, available)
                if any((pad_top, pad_right, pad_bottom, pad_left)):
                    if abs(pad_top - pad_right) < 0.01 and abs(pad_top - pad_bottom) < 0.01 and abs(pad_top - pad_left) < 0.01:
                        empty_args.append(f"padding = {pad_top:.1f}")
                    else:
                        for label, value in (("paddingTop", pad_top), ("paddingRight", pad_right),
                                             ("paddingBottom", pad_bottom), ("paddingLeft", pad_left)):
                            if value:
                                empty_args.append(f"{label} = {value:.1f}")
                for css_name, node_name in (("min-width", "minWidth"), ("max-width", "maxWidth"),
                                            ("min-height", "minHeight"), ("max-height", "maxHeight")):
                    if css_name.endswith("width"):
                        basis = available if available is not None else self.width
                    else:
                        basis = available_height if available_height is not None else self.height
                    parsed_limit = resolved_limit(style, css_name, basis)
                    if parsed_limit is not None and (parsed_limit > 0 or
                                                     (parsed_limit >= 0 and css_name.startswith("min"))):
                        set_named_arg(empty_args, node_name, f"{kes_double(parsed_limit)}")
                if ratio_value:
                    empty_args.append(f"aspectRatio = {ratio_value:.4f}")
                if style.get("position", "").strip() == "relative":
                    empty_args.append("position = 3")
                    relative_height = available_height
                    if relative_height is None and isinstance(element.parent, Element):
                        parent_style = declared_style(element.parent, rules, variables, self.width,
                                                      self.unsupported, "style.css")
                        relative_height = first_length(parent_style, "height")
                    for side in ("left", "top", "right", "bottom"):
                        basis = available if side in {"left", "right"} else (relative_height or self.height)
                        value = parse_length(style.get(side, "").strip(), basis)
                        if value is not None:
                            empty_args.append(f"{side} = {value:.1f}")
                if clips_overflow(style):
                    empty_args.append("clip = true")
                empty_align_self = {"flex-start": 1, "start": 1, "center": 2, "flex-end": 3,
                                    "end": 3, "stretch": 4}.get(style.get("align-self", "").strip(), 0) \
                    if parent_is_flex_item(element, rules, variables, self.unsupported) else 0
                if empty_align_self == 0 and isinstance(element.parent, Element):
                    margin_tokens = style.get("margin", "").split()
                    auto_left = style.get("margin-left", "").strip() == "auto"
                    auto_right = style.get("margin-right", "").strip() == "auto"
                    if len(margin_tokens) == 1:
                        auto_left = auto_right = margin_tokens[0] == "auto"
                    elif len(margin_tokens) == 2:
                        auto_left = auto_right = margin_tokens[1] == "auto"
                    elif len(margin_tokens) == 3:
                        auto_right, auto_left = margin_tokens[1] == "auto", margin_tokens[2] == "auto"
                    elif len(margin_tokens) >= 4:
                        auto_right, auto_left = margin_tokens[1] == "auto", margin_tokens[3] == "auto"
                    if auto_left or auto_right:
                        parent_style = declared_style(element.parent, rules, variables, self.width,
                                                      self.unsupported, "style.css")
                        parent_display = parent_style.get("display", "").strip()
                        row_flex = (parent_display in {"flex", "inline-flex"}
                                    and flex_direction(parent_style).startswith("row"))
                        if not row_flex:
                            empty_align_self = 2 if auto_left and auto_right else (3 if auto_left else 1)
                if empty_align_self:
                    empty_args.append(f"alignSelf = {empty_align_self}")
                margin_top, margin_right, margin_bottom, margin_left = margin_edges(style, available)
                for side, margin_value in (("Top", margin_top), ("Right", margin_right),
                                           ("Bottom", margin_bottom), ("Left", margin_left)):
                    if margin_value:
                        empty_args.append(f"margin{side} = {margin_value:.1f}")
                background_value = background_style
                paint = None
                paint_png = None
                # Painted gradient assets are generated outside the .kes
                # expression tree, so their CSS colours need the accumulated
                # filter chain directly.
                paint_value = (filter_css_colors(background_value, self.filter_chain)
                               if self.filter_chain else background_value)
                # A filter that pushes a stop outside [0, 1] must be applied per
                # sampled pixel, so such gradients take the sampled paint path.
                stops_clamp = filter_stops_leave_gamut(background_value, self.filter_chain)
                repeat_args = (repeating_gradient_args(style, background_value, empty_w, empty_h)
                               if "repeating-" in background_value and not self.filter_chain else None)
                if repeat_args is not None:
                    empty_args.extend(repeat_args)
                    if empty_radius:
                        empty_args.append(f"radius = {empty_radius:.1f}")
                    return f"box({', '.join(empty_args)})"
                conic_args = conic_gradient_args(style, background_value) if background_value.count("-gradient(") == 1 else None
                if conic_args is not None:
                    empty_args.extend(conic_args)
                    if empty_radius:
                        empty_args.append(f"radius = {empty_radius:.1f}")
                    return f"box({', '.join(empty_args)})"
                color_count = len(re.findall(r"#[0-9a-fA-F]{3,8}|(?:rgba?|hsla?)\([^)]*\)|\btransparent\b", background_value))
                # A layer with explicit stop positions needs the native multi-stop gradient. A layer that
                # gradient_multi cannot express keeps the whole background on the vector paint path.
                explicit_stops = any(
                    has_explicit_stop_positions(layer) and gradient_layer_multi(style, layer) is None
                    for layer in raw_gradient_layers(background_value))
                if ("repeating-" in background_value or "conic-gradient" in background_value
                        or background_value.count("-gradient(") >= 2 or stops_clamp or explicit_stops
                        or (color_count >= 3 and gradient_multi(style) is None)):
                    if background_value.count("-gradient(") == 1:
                        if "conic-gradient" in background_value:
                            paint_png = paint_conic_png(paint_value, empty_w, empty_h, empty_radius)
                        elif "repeating-linear" in background_value or "repeating-radial" in background_value:
                            paint_png = paint_repeating_png(paint_value, empty_w, empty_h)
                    # Only a single gradient layer needs the Pillow raster. A layered background falls through to
                    # the layered native split or the vector paint path, which handle several layers.
                    if (background_value.count("-gradient(") == 1 and paint_png is None and Image is None and (
                            "conic-gradient" in background_value or "repeating-linear" in background_value
                            or "repeating-radial" in background_value)):
                        raise SystemExit("Pillow is required to rasterize conic and repeating gradients; "
                                         "install tools/web2kui/requirements.txt with the same Python that runs web2kui")
                    if paint_png is None:
                        raw_layers = raw_gradient_layers(background_value)
                        layered = None
                        # A layer the native gradient cannot express keeps the whole background on the
                        # vector paint path. The layered split would rebuild it as a two-colour gradient.
                        if (not explicit_stops and len(raw_layers) >= 2 and
                                not style.get("position", "").strip() in {"relative", "absolute", "fixed"} and
                                all(any(kind in layer for kind in ("linear-gradient", "radial-gradient"))
                                    for layer in raw_layers)):
                            bottom = gradient_layer_args(style, raw_layers[-1])
                            tops = [gradient_layer_args(style, layer)
                                    for layer in reversed(raw_layers[:-1])]
                            if bottom is not None and all(item is not None for item in tops):
                                layered = (bottom, tops)
                        if layered is not None:
                            bottom, tops = layered
                            empty_args.extend(bottom)
                            if empty_fill is not None:
                                empty_args.append(f"fillColor = {self.color_literal(empty_fill)}")
                            if empty_radius:
                                empty_args.append(f"radius = {empty_radius:.1f}")
                            corners = corner_radii(style, empty_w, empty_h)
                            if corners is not None:
                                empty_args.extend([f"radiusTL = {corners[0]:.1f}", f"radiusTR = {corners[1]:.1f}",
                                                   f"radiusBL = {corners[3]:.1f}", f"radiusBR = {corners[2]:.1f}"])
                            empty_args.append("position = 3")
                            children = []
                            for layer_index, top in enumerate(tops):
                                child = [f'key = "{key}-layer-{layer_index}"',
                                         f"width = {empty_w:.1f}", f"height = {empty_h:.1f}",
                                         "shrink = 0.0", "position = 1", "left = 0.0",
                                         "top = 0.0"]
                                child.extend(top)
                                if empty_radius:
                                    child.append(f"radius = {empty_radius:.1f}")
                                if corners is not None:
                                    child.extend([f"radiusTL = {corners[0]:.1f}", f"radiusTR = {corners[1]:.1f}",
                                                  f"radiusBL = {corners[3]:.1f}", f"radiusBR = {corners[2]:.1f}"])
                                children.append(f"box({', '.join(child)})")
                            empty_args.append(f"children = [{', '.join(children)}]")
                            return f"box({', '.join(empty_args)})"
                        if stops_clamp:
                            paint = paint_svg(background_value, empty_w, empty_h, empty_radius,
                                              colour_transform=filter_colour_transform(self.filter_chain))
                        else:
                            paint = paint_svg(paint_value, empty_w, empty_h, empty_radius)
                if paint_png is not None:
                    paint_rel = Path("evidence/S2/generated") / self.source.name / "assets" / "paint" / f"{key}.png"
                    paint_dest = ROOT / paint_rel
                    paint_dest.parent.mkdir(parents=True, exist_ok=True)
                    paint_png.save(paint_dest)
                elif paint is not None:
                    paint_rel = Path("evidence/S2/generated") / self.source.name / "assets" / "paint" / f"{key}.svg"
                    paint_dest = ROOT / paint_rel
                    paint_dest.parent.mkdir(parents=True, exist_ok=True)
                    paint_dest.write_text(paint, encoding="utf-8")
                if paint is not None or paint_png is not None:
                    if style.get("position", "").strip() in {"absolute", "fixed"}:
                        empty_args.append("position = 4" if style.get("position", "").strip() == "fixed"
                                          else "position = 1")
                        vertical_basis = available_height or (available * 0.48 if available else None)
                        if available_height is None and isinstance(element.parent, Element):
                            parent_style = declared_style(element.parent, rules, variables, self.width,
                                                          self.unsupported, "style.css")
                            vertical_basis = first_length(parent_style, "height") or vertical_basis
                        for side, basis in (("left", available), ("right", available),
                                            ("top", vertical_basis), ("bottom", vertical_basis)):
                            raw = style.get(side, "").strip()
                            if not raw:
                                continue
                            value = parse_length(raw, basis)
                            if value is None:
                                value = first_length(style, side)
                            if value is not None:
                                empty_args.append(f"{side} = {value:.1f}")
                    path_literal = os.path.relpath(paint_dest, ROOT)
                    if empty_radius:
                        empty_args.append(f"radius = {empty_radius:.1f}")
                    empty_args.append("clip = true")
                    paint_image = f'image(key = "{key}-paint", path = "{self.escape(path_literal)}", width = {empty_w:.1f}, height = {empty_h:.1f}, radius = {empty_radius:.1f})' 
                    empty_args.append(f"children = [{paint_image}]")
                    return f"box({', '.join(empty_args)})"
                background_image = background_url(style)
                empty_border, empty_border_color = border(style, self.unsupported, "style.css", element.line)

                def append_empty_border(args: list[str]) -> None:
                    if empty_border:
                        args.append(f"borderWidth = {empty_border:.1f}")
                        if empty_border_color is not None:
                            args.append(f"borderColor = {self.color_literal(empty_border_color)}")
                    empty_sides = [border_side(style, "left"), border_side(style, "top"),
                                   border_side(style, "right"), border_side(style, "bottom")]
                    if any(empty_sides):
                        side_colors = [border_side_color(style, side)
                                       for side in ("left", "top", "right", "bottom")]
                        base_side_color = next((color for color in side_colors if color),
                                               empty_border_color or 0xFFFFFFFF)
                        args.append(f"borderColor = {self.color_literal(base_side_color)}")
                        for label, color_label, value, color in zip(
                                ("borderSideLeft", "borderSideTop", "borderSideRight", "borderSideBottom"),
                                ("borderLeftColor", "borderTopColor", "borderRightColor", "borderBottomColor"),
                                empty_sides, side_colors):
                            if value:
                                args.append(f"{label} = {value:.1f}")
                                args.append(f"{color_label} = {self.color_literal(color or base_side_color)}")
                    self.add_border_style(args, style, outline=False)

                background_fixed = ("fixed" in style.get("background-attachment", "").lower().split()
                                    or " fixed" in (" " + style.get("background", "").lower() + " "))
                if background_image and background_fixed:
                    if not style.get("background-attachment"):
                        self.unsupported.append(
                            ("style.css", element.line, f"background: {style.get('background')}",
                             "background-attachment: fixed is outside the declared subset", "ignored"))
                    background_image = None
                if background_image and empty_w and empty_h:
                    source_asset = (self.source / background_image).resolve()
                    if (source_asset.exists() and self.filter_chain and
                            source_asset.suffix.lower() != ".svg" and
                            not is_raster_asset(source_asset)):
                        detail = "non-SVG background"
                        self.unsupported.append(
                            ("index.html", element.line,
                             f"background-image: {background_image}",
                             f"{detail} under a CSS filter cannot be transformed exactly",
                             "skipped rather than painted unfiltered"))
                    elif source_asset.exists():
                        asset_reference = background_image
                        if not self.filter_chain:
                            source_asset, asset_reference = self.engine_readable(
                                source_asset, asset_reference, element.line, f"background-image: {background_image}")
                        dest_rel = (Path("evidence/S2/generated") / self.source.name /
                                    "assets" / self.filtered_asset_name(Path(asset_reference).name, key))
                        dest = ROOT / dest_rel
                        dest.parent.mkdir(parents=True, exist_ok=True)
                        if (self.filter_chain and is_raster_asset(source_asset) and
                                source_asset.suffix.lower() != ".svg"):
                            dest = self.filtered_raster_copy(
                                source_asset, element.line,
                                f"background-image: {background_image}")
                        else:
                            self.write_background_asset(source_asset, dest, element.line)
                        if empty_fill is not None:
                            empty_args.append(f"fillColor = {self.color_literal(empty_fill)}")
                        pad_top, pad_right, pad_bottom, pad_left = padding_edges(style, available)
                        edge_border = empty_border or 0.0
                        border_left = border_side(style, "left") or edge_border
                        border_right = border_side(style, "right") or edge_border
                        border_top = border_side(style, "top") or edge_border
                        border_bottom = border_side(style, "bottom") or edge_border
                        if uses_content_box(tag, style):
                            content_w, content_h = empty_w, empty_h
                        else:
                            content_w = max(empty_w - pad_left - pad_right - border_left - border_right, 0.0)
                            content_h = max(empty_h - pad_top - pad_bottom - border_top - border_bottom, 0.0)
                        paint_w = content_w + pad_left + pad_right
                        paint_h = content_h + pad_top + pad_bottom
                        child_left = 0.0
                        child_top = 0.0
                        if paint_w > 0.0 and paint_h > 0.0:
                            position = background_position(style)
                            explicit = background_explicit_size(style, paint_w, paint_h)
                            repeat_mode, repeat_text = background_repeat_mode(style)
                            repeat = (style.get("background-repeat", "").strip().lower()
                                      or style.get("background", "").strip().lower())
                            repeat_code = REPEAT_CODE.get(repeat_mode)
                            image_args = None
                            if repeat_code is not None and repeat_code > 0:
                                tiling, issue = background_tiling(style, source_asset, paint_w, paint_h)
                                if tiling is not None:
                                    image_args = [f'key = "{key}-bg"',
                                                  f'path = "{os.path.relpath(dest, ROOT)}"',
                                                  "position = 1",
                                                  f"left = {background_offset_literal(child_left)}",
                                                  f"top = {background_offset_literal(child_top)}",
                                                  f"width = {paint_w:.4f}", f"height = {paint_h:.4f}",
                                                  "fit = 2", "shrink = 0.0",
                                                  f"repeat = {repeat_code}",
                                                  f"tileWidth = {tiling.tile_width:.4f}",
                                                  f"tileHeight = {tiling.tile_height:.4f}",
                                                  f"tileOffsetX = {tiling.offset_x:.4f}",
                                                  f"tileOffsetY = {tiling.offset_y:.4f}"]
                                    if empty_radius:
                                        empty_args.append(f"radius = {empty_radius:.1f}")
                                    corners = corner_radii(style, empty_w, empty_h)
                                    if corners is not None:
                                        empty_args.extend([f"radiusTL = {corners[0]:.1f}",
                                                           f"radiusTR = {corners[1]:.1f}",
                                                           f"radiusBL = {corners[3]:.1f}",
                                                           f"radiusBR = {corners[2]:.1f}"])
                                    if (empty_radius or corners is not None) and "clip = true" not in empty_args:
                                        empty_args.append("clip = true")
                                else:
                                    self.unsupported.append(
                                        ("index.html", element.line,
                                         f"background-repeat: {repeat_text}",
                                         issue or "background tiling cannot be resolved exactly",
                                         "single no-repeat tile"))
                                    repeat = "no-repeat"
                            if image_args is None:
                                if explicit is not None and "no-repeat" in repeat:
                                    image_w, image_h = explicit
                                    if position.unsupported:
                                        self.unsupported.append(
                                            ("index.html", element.line,
                                             f"background-position: {position.text}",
                                             position.unsupported, "keyword/percentage fallback"))
                                    image_args = [
                                        f'key = "{key}-bg"', f'path = "{os.path.relpath(dest, ROOT)}"',
                                        "position = 1",
                                        f"left = {background_offset_literal(child_left + background_axis_offset(position.x, image_w, paint_w))}",
                                        f"top = {background_offset_literal(child_top + background_axis_offset(position.y, image_h, paint_h))}",
                                        f"width = {image_w:.1f}", f"height = {image_h:.1f}",
                                        f"fit = {0 if svg_preserves_aspect(source_asset) else 2}",
                                        "shrink = 0.0"]
                                else:
                                    if position.unsupported or position.x.absolute or position.y.absolute:
                                        reason = (position.unsupported or
                                                  "absolute background offset needs an explicit background-size and no-repeat")
                                        self.unsupported.append(
                                            ("index.html", element.line,
                                             f"background-position: {position.text}",
                                             reason, "object-position"))
                                    size_text = (style.get("background-size", "").strip().lower()
                                                 or style.get("background", "").strip().lower())
                                    intrinsic = not any(keyword in size_text
                                                        for keyword in ("cover", "contain", "100%"))
                                    image_args = [
                                        f'key = "{key}-bg"', f'path = "{os.path.relpath(dest, ROOT)}"',
                                        "position = 1",
                                        f"left = {background_offset_literal(child_left)}",
                                        f"top = {background_offset_literal(child_top)}",
                                        f"width = {paint_w:.1f}", f"height = {paint_h:.1f}",
                                        f"fit = {3 if intrinsic else background_fit(style)}", "shrink = 0.0",
                                        f"objectPositionX = {position.x.fraction:.4f}",
                                        f"objectPositionY = {position.y.fraction:.4f}"]
                            if (empty_radius or empty_border) and "clip = true" not in empty_args:
                                empty_args.append("clip = true")
                            positioned = self.box_position_args(style, available, available_height)
                            empty_args.extend(positioned if positioned else ["position = 3"])
                            append_empty_border(empty_args)
                            empty_args.append(f"children = [image({', '.join(image_args)})]")
                            return f"box({', '.join(empty_args)})"
                    else:
                        self.unsupported.append(("index.html", element.line,
                                                 f"background-image: {background_image}",
                                                 "missing asset", "skipped"))
                if empty_fill is not None:
                    empty_args.append(f"fillColor = {self.color_literal(empty_fill)}")
                append_empty_border(empty_args)
                self.add_outline_style(empty_args, style)
                for item in state_visual_args(element, rules, variables, ":hover", "hover",
                                              self.unsupported):
                    empty_args.append(item)
                for item in state_visual_args(element, rules, variables, ":active", "active",
                                              self.unsupported):
                    empty_args.append(item)
                multi = gradient_multi(style)
                empty_grad = gradient(style)
                if multi is not None:
                    angle = gradient_angle(multi.get("prelude", ""), empty_w, empty_h) % 360.0
                    if multi["mode"] == 2:
                        if radial_ellipse(style):
                            empty_args.append("gradientRadialEllipse = 1")
                        size_mode = radial_size(style)
                        if size_mode:
                            empty_args.append(f"gradientRadialSize = {size_mode}")
                    empty_args.extend([
                        f"gradientA = 0x{multi['a']:08X}", f"gradientB = 0x{multi['b']:08X}",
                        f"gradientC = 0x{multi['c']:08X}", f"gradientD = 0x{multi['d']:08X}",
                        f"gradientCPos = {multi['cp']:.4f}", f"gradientDPos = {multi['dp']:.4f}",
                        f"gradientCenterX = {multi['cx']:.4f}", f"gradientCenterY = {multi['cy']:.4f}",
                        f"gradientMode = {multi['mode']}", f"gradientAngle = {angle:.1f}"])
                elif empty_grad is not None:
                    simple_angle = (gradient_angle(background_text, empty_w, empty_h)
                                    if empty_grad[2] == 1 else empty_grad[3])
                    empty_args.extend([f"gradientA = 0x{empty_grad[0]:08X}", f"gradientB = 0x{empty_grad[1]:08X}",
                                       f"gradientMode = {empty_grad[2]}", f"gradientAngle = {simple_angle:.1f}"])
                    if empty_grad[2] == 2:
                        if radial_ellipse(style):
                            empty_args.append("gradientRadialEllipse = 1")
                        size_mode = radial_size(style)
                        if size_mode:
                            empty_args.append(f"gradientRadialSize = {size_mode}")
                    if empty_grad[2] == 2:
                        cx, cy = gradient_center(style)
                        empty_args.extend([f"gradientCenterX = {cx:.4f}", f"gradientCenterY = {cy:.4f}"])
                if (percent_radius_value is None and percent_path_allowed and
                        slash_percent is not None and (multi is not None or empty_grad is not None)):
                    percent_radius_value = slash_percent
                    empty_radius = 0.0
                if percent_radius_value is not None:
                    empty_args.append(f"radiusPercentX = {percent_radius_value[0]:.4f}")
                    empty_args.append(f"radiusPercentY = {percent_radius_value[1]:.4f}")
                if empty_radius:
                    empty_args.append(f"radius = {empty_radius:.1f}")
                corners = corner_radii(style, empty_w, empty_h)
                if corners is not None and percent_radius_value is None:
                    empty_args.extend([f"radiusTL = {corners[0]:.1f}", f"radiusTR = {corners[1]:.1f}",
                                       f"radiusBL = {corners[3]:.1f}", f"radiusBR = {corners[2]:.1f}"])
                box_plan = transform_plan(style, empty_w, empty_h)
                empty_args.extend(self.base_transform_args(box_plan, element, style,
                                                           absolute=style.get("position", "").strip() in {"absolute", "fixed"}))
                timing = transition_timing(style)
                if timing is not None:
                    transition_ms, transition_delay, transition_easing = timing[0], timing[1], timing[2]
                    empty_args.append(f"transitionMs = {transition_ms:.1f}")
                    if transition_delay > 0.0:
                        empty_args.append(f"transitionDelayMs = {transition_delay:.1f}")
                    empty_args.append(f"transitionEasing = {transition_easing}")
                    if timing[3] is not None:
                        for label, value in zip(("transitionBezierX1", "transitionBezierY1",
                                                 "transitionBezierX2", "transitionBezierY2"), timing[3]):
                            empty_args.append(f"{label} = {value:.4f}")
                    if timing[4] is not None:
                        empty_args.append(f"transitionSteps = {timing[4][0]}")
                        empty_args.append(f"transitionStepsJump = {timing[4][1]}")
                    if not transition_covers_fill(style):
                        empty_args.append("transitionFill = false")
                    if not transition_covers(style, ("opacity",)):
                        empty_args.append("transitionOpacity = false")
                    if not transition_covers(style, ("border-radius", "radius")):
                        empty_args.append("transitionRadius = false")
                    if not transition_covers(style, LAYOUT_TRANSITION_PROPERTIES):
                        empty_args.append("transitionLayout = false")
                    if not transition_covers(style, TRANSFORM_TRANSITION_PROPERTIES):
                        empty_args.append("transitionTransform = false")
                    if not transition_covers(style, BASIS_TRANSITION_PROPERTIES):
                        empty_args.append("transitionBasis = false")
                    if not transition_covers(style, ("box-shadow", "shadow")):
                        empty_args.append("transitionShadow = false")
                self.add_shadow_args(empty_args, style)
                if style.get("position", "").strip() == "sticky":
                    empty_args.append("position = 2")
                    empty_args.append(f"top = {first_length(style, 'top') or 0.0:.1f}")
                if style.get("position", "").strip() in {"absolute", "fixed"}:
                    fixed = style.get("position", "").strip() == "fixed"
                    empty_args.append("position = 4" if fixed else "position = 1")
                    horizontal_basis = self.width if fixed else available
                    vertical_basis = self.height if fixed else (
                        available_height or (available * 0.48 if available else None))
                    if not fixed and available_height is None and isinstance(element.parent, Element):
                        parent_style = declared_style(element.parent, rules, variables, self.width,
                                                      self.unsupported, "style.css")
                        vertical_basis = first_length(parent_style, "height") or vertical_basis
                    shift = transform_plan(style, empty_w, empty_h).offsets
                    placed: set[str] = set()
                    for side, basis in (("left", horizontal_basis), ("right", horizontal_basis),
                                        ("top", vertical_basis), ("bottom", vertical_basis)):
                        raw = style.get(side, "").strip()
                        if not raw:
                            continue
                        value = parse_length(raw, basis)
                        if value is None:
                            value = first_length(style, side)
                        if value is not None:
                            if side in ("left", "top"):
                                placed.add(side)
                                value += shift[0] if side == "left" else shift[1]
                            empty_args.append(f"{side} = {value:.1f}")
                    empty_args.extend(absolute_shift_args(shift, "left" in placed, "top" in placed))
                return f"box({', '.join(empty_args)})"

        pad = padding(style) or 0.0
        edges = padding_edges(style, available)
        margins = box_edges(style, "margin")
        # A gap affects flex/grid formatting, not ordinary block flow.
        if style.get("display") in {"flex", "grid"}:
            if style.get("display") == "grid":
                gap = gap_length(style, "row")
            elif flex_direction(style) == "column":
                gap = gap_length(style, "column")
            else:
                gap = gap_length(style, "row")
        else:
            gap = 0.0
        width = first_length(style, "width")
        raw_width = style.get("width", "").strip()
        if width is None and raw_width and "calc(" in raw_width:
            width = parse_length(raw_width, available)
        if width is None and raw_width.endswith("%"):
            try:
                percent_base = available if available is not None else self.width
                parent_px = first_length(parent_style, "width")
                if parent_px is not None:
                    p_left, _, p_right, _ = box_edges(parent_style, "padding")
                    percent_base = max(parent_px - p_left - p_right, 0.0)
                width = (percent_base * float(raw_width[:-1]) / 100.0)
            except ValueError:
                width = None
        height = first_length(style, "height")

        align = 0
        align_items = style.get("align-items", "")
        align = {"flex-start": 1, "center": 2, "flex-end": 3, "stretch": 4, "baseline": 5}.get(align_items, 0)
        justify_value = style.get("justify-content")
        justify = {"flex-start": 1, "center": 2, "flex-end": 3, "space-between": 4,
                   "space-around": 5, "space-evenly": 6}.get(justify_value, 0)
        display = style.get("display")
        if display == "none":
            return ""
        raw_display = style.values.get("display", "").strip().lower()
        out_of_flow = (style.get("float", "").strip().lower() in {"left", "right"}
                       or style.get("position", "").strip().lower() in {"absolute", "fixed"})
        blockified = raw_display in {"inline-block", "inline-flex", "inline-grid"} and not out_of_flow
        if display and display not in {"block", "flex", "grid"} and not blockified:
            self.unsupported.append(("style.css", element.line, f"display: {display}",
                                     "display mode is outside the subset", "converted as flex column"))
        grid_cell_model = False
        if display == "grid":
            # Grid tracks are aligned by the row/cell emitter.  Mapping a grid
            # justify-content onto this node's flex axis moves the rows instead.
            justify = 0
            layout_cols, layout_rows = grid_tracks(style)
            grid_basis = width if width is not None else available
            if grid_basis is not None:
                grid_basis = max(0.0, grid_basis - 2.0 * pad)
            auto_columns = auto_track_count(style, grid_basis)
            grid_cell_model = (auto_columns > 1 or len(layout_cols) > 1 or len(layout_rows) > 1)
            justify_items = style.get("justify-items", "").strip()
            if justify_items and not grid_cell_model:
                item_align = GRID_ITEM_ALIGN.get(justify_items)
                if item_align is not None:
                    # With one implicit track the track is the full content
                    # width, so the column's cross-axis alignment is exactly
                    # justify-items.  With one narrower explicit track it would
                    # centre inside the container instead of the track.
                    track_px = (track_size(layout_cols[0], width if width is not None else available)[0]
                                if len(layout_cols) == 1 else None)
                    if track_px is not None:
                        self.unsupported.append((
                            "style.css", element.line, f"justify-items: {justify_items}",
                            "single explicit grid track is narrower than the container",
                            "start"))
                    else:
                        align = item_align
                elif justify_items not in {"normal", "legacy"}:
                    self.unsupported.append((
                        "style.css", element.line, f"justify-items: {justify_items}",
                        "alignment value is outside the supported subset", "start"))
            if (justify_value and not grid_cell_model
                    and justify_value not in {"normal", "stretch", "start", "flex-start", "left"}):
                fixed_track = (len(layout_cols) == 1 and
                               track_size(layout_cols[0], width if width is not None else available)[0]
                               is not None)
                if fixed_track:
                    self.unsupported.append((
                        "style.css", element.line, f"justify-content: {justify_value}",
                        "single explicit grid track cannot be aligned in the cell model",
                        "start"))
        self.counter += 1

        def common() -> list[str]:
            nonlocal width, height
            args: list[str] = [f"shrink = {kes_double(item_shrink)}"]
            if uses_content_box(tag, style):
                args.append("boxSizing = 1")
            for css_name, node_name in (("min-width", "minWidth"), ("max-width", "maxWidth"),
                                        ("min-height", "minHeight"), ("max-height", "maxHeight")):
                if css_name.endswith("width"):
                    basis = available if available is not None else self.width
                else:
                    basis = available_height if available_height is not None else self.height
                parsed = resolved_limit(style, css_name, basis)
                if parsed is not None and (parsed > 0 or (parsed >= 0 and css_name.startswith("min"))):
                    set_named_arg(args, node_name, f"{kes_double(parsed)}")
            if item_grow:
                args.append(f"grow = {kes_double(item_grow)}")
            if explicit_min_zero:
                set_named_arg(args, "minHeight", "-2.0")
            elif min_height:
                set_named_arg(args, "minHeight", f"{kes_double(min_height)}")
            if width is not None:
                args.append(f"width = {width:.1f}")
            if height is not None:
                args.append(f"height = {height:.1f}")
            if pad and len(set(edges)) == 1:
                args.append(f"padding = {pad:.1f}")
            elif any(edges):
                labels = ("paddingTop", "paddingRight", "paddingBottom", "paddingLeft")
                for label, edge in zip(labels, edges):
                    if edge:
                        args.append(f"{label} = {edge:.1f}")
            if any(margins):
                labels = ("marginTop", "marginRight", "marginBottom", "marginLeft")
                for label, edge in zip(labels, margins):
                    if edge:
                        args.append(f"{label} = {edge:.1f}")
            args.extend(self.base_transform_args(transform_plan(style, width, height), element, style,
                                                 absolute=style.get("position", "").strip() in {"absolute", "fixed"}))
            if style.get("display") in {"flex", "grid"}:
                gap_width = width if width is not None else available
                gap_height = height if height is not None else available_height
                if not uses_content_box(tag, style):
                    gap_pad_top, gap_pad_right, gap_pad_bottom, gap_pad_left = padding_edges(style, available)
                    gap_border = border(style, self.unsupported, "style.css", element.line)[0] or 0.0
                    if gap_width is not None:
                        gap_width = max(gap_width - gap_pad_left - gap_pad_right - gap_border * 2.0, 0.0)
                    if gap_height is not None:
                        gap_height = max(gap_height - gap_pad_top - gap_pad_bottom - gap_border * 2.0, 0.0)
                horizontal_gap = gap_length(style, "row", gap_width, gap_height)
                vertical_gap = gap_length(style, "column", gap_width, gap_height)
                if horizontal_gap == vertical_gap:
                    if horizontal_gap:
                        args.append(f"gap = {horizontal_gap:.1f}")
                else:
                    if vertical_gap:
                        args.append(f"rowGap = {vertical_gap:.1f}")
                    if horizontal_gap:
                        args.append(f"columnGap = {horizontal_gap:.1f}")
            align_content = {"flex-start": 1, "start": 1, "center": 2, "flex-end": 3, "end": 3,
                             "stretch": 4, "baseline": 5, "space-between": 6,
                             "space-around": 7, "space-evenly": 8}.get(
                                 style.get("align-content", "").strip(), 0)
            if flex_wrap_value(style) == "wrap":
                if align_content == 0:
                    align_content = 4
                args.append(f"alignContent = {align_content}")
            align_self = {"flex-start": 1, "start": 1, "center": 2, "flex-end": 3, "end": 3, "stretch": 4}.get(
                style.get("align-self", "").strip(), 0) \
                if parent_is_flex_item(element, rules, variables, self.unsupported) else 0
            if align_self == 0 and isinstance(element.parent, Element):
                margin_tokens = style.get("margin", "").split()
                auto_left = style.get("margin-left", "").strip() == "auto"
                auto_right = style.get("margin-right", "").strip() == "auto"
                if len(margin_tokens) == 1:
                    auto_left = auto_right = margin_tokens[0] == "auto"
                elif len(margin_tokens) == 2:
                    auto_left = auto_right = margin_tokens[1] == "auto"
                elif len(margin_tokens) == 3:
                    auto_right, auto_left = margin_tokens[1] == "auto", margin_tokens[2] == "auto"
                elif len(margin_tokens) >= 4:
                    auto_right, auto_left = margin_tokens[1] == "auto", margin_tokens[3] == "auto"
                if auto_left or auto_right:
                    parent_style = declared_style(element.parent, rules, variables, self.width,
                                                  self.unsupported, "style.css")
                    parent_display = parent_style.get("display", "").strip()
                    row_flex = (parent_display in {"flex", "inline-flex"}
                                and flex_direction(parent_style).startswith("row"))
                    if not row_flex:
                        align_self = 2 if auto_left and auto_right else (3 if auto_left else 1)
            if align_self:
                args.append(f"alignSelf = {align_self}")
            ratio_value = aspect_ratio_value(style)
            if ratio_value:
                args.append(f"aspectRatio = {ratio_value:.4f}")
            if clips_overflow(style):
                args.append("clip = true")
            args.extend(focus_visual_args(element, rules, variables, self.unsupported))
            title = element.attr("title")
            if title:
                args.append(f'tooltip = "{self.escape(title)}"')
            cursor_name = style.get("cursor", "").strip()
            asset = cursor_asset(self.source, self.out, cursor_name)
            if asset is not None:
                args.append(f'cursorImage = "{asset[0]}"')
                args.append(f"cursorHotspotX = {asset[1][0]:.1f}")
                args.append(f"cursorHotspotY = {asset[1][1]:.1f}")
            elif cursor_name in CSS_CURSORS:
                args.append(f"cursor = {CSS_CURSORS[cursor_name]}")
            self.add_border_style(args, style)
            hover_state = state_visual_args(element, rules, variables, ":hover", "hover", self.unsupported)
            active_state = state_visual_args(element, rules, variables, ":active", "active", self.unsupported)
            for item in hover_state + active_state:
                if item.startswith("hoverFillColor = ") or item.startswith("activeFillColor = "):
                    name, raw = item.split(" = ", 1)
                    args.append(f"{name} = {self.color_literal(int(raw, 16))}")
                else:
                    args.append(item)
            if hover_state or active_state:
                timing = transition_timing(style)
                if timing is not None and timing[0] > 0:
                    args.append(f"transitionMs = {timing[0]:.1f}")
                    if timing[1] > 0:
                        args.append(f"transitionDelayMs = {timing[1]:.1f}")
                    args.append(f"transitionEasing = {timing[2]}")
                    if timing[3] is not None:
                        for label, value in zip(("transitionBezierX1", "transitionBezierY1",
                                                 "transitionBezierX2", "transitionBezierY2"), timing[3]):
                            args.append(f"{label} = {value:.4f}")
                    if timing[4] is not None:
                        args.append(f"transitionSteps = {timing[4][0]}")
                        args.append(f"transitionStepsJump = {timing[4][1]}")
                    if not transition_covers_fill(style):
                        args.append("transitionFill = false")
                    if not transition_covers(style, ("opacity",)):
                        args.append("transitionOpacity = false")
                    if not transition_covers(style, ("border-radius", "radius")):
                        args.append("transitionRadius = false")
                    if not transition_covers(style, LAYOUT_TRANSITION_PROPERTIES):
                        args.append("transitionLayout = false")
                    if not transition_covers(style, TRANSFORM_TRANSITION_PROPERTIES):
                        args.append("transitionTransform = false")
                    if not transition_covers(style, BASIS_TRANSITION_PROPERTIES):
                        args.append("transitionBasis = false")
                    if not transition_covers(style, ("box-shadow", "shadow")):
                        args.append("transitionShadow = false")
            if fill is not None:
                args.append(f"fillColor = {self.color_literal(fill)}")
            if radius:
                args.append(f"radius = {radius:.1f}")
            sides = [border_side(style, "left"), border_side(style, "top"),
                     border_side(style, "right"), border_side(style, "bottom")]
            side_color = border_color
            if any(sides) and not border_width:
                side_color = (border_side_color(style, "top") or
                              border_side_color(style, "right") or
                              border_side_color(style, "bottom") or
                              border_side_color(style, "left") or border_color)
            if border_width:
                args.append(f"borderWidth = {border_width:.1f}")
                self.add_border_style(args, style)
            if border_width or any(sides):
                args.append(f"borderColor = {self.color_literal(side_color)}")
            if any(sides):
                labels = ("borderSideLeft", "borderSideTop", "borderSideRight", "borderSideBottom")
                color_labels = ("borderLeftColor", "borderTopColor", "borderRightColor", "borderBottomColor")
                for label, color_label, value, side in zip(labels, color_labels, sides, ("left", "top", "right", "bottom")):
                    if value:
                        args.append(f"{label} = {value:.1f}")
                        side_color = border_side_color(style, side)
                        if side_color is not None:
                            args.append(f"{color_label} = {self.color_literal(side_color)}")
            background_text = style.get("background-image") or style.get("background") or ""
            multi = gradient_multi(style)
            conic = conic_gradient_args(style, background_text) if "conic-gradient" in background_text else None
            if multi is not None:
                args.extend(multi_args(multi))
            elif conic is not None:
                args.extend(conic)
            else:
                grad = gradient(style)
                if grad is not None:
                    args.append(f"gradientA = 0x{grad[0]:08X}")
                    args.append(f"gradientB = 0x{grad[1]:08X}")
                    args.append(f"gradientMode = {grad[2]}")
                    angle = grad[3] % 360.0
                    args.append(f"gradientAngle = {angle:.1f}")
            self.add_shadow_args(args, style)
            add_opacity_arg(args, style)
            weight = style.get("font-weight")
            if weight:
                try:
                    args.append(f"fontWeight = {float(weight):.0f}")
                except ValueError:
                    pass
            grow, _, _ = flex_components(style)
            if grow or "flex-grow" in style.values or "flex" in style.values:
                args.append(f"grow = {grow:.1f}")
            basis = flex_basis_value(style, element, rules, variables, self.width,
                                     self.unsupported, available, available_height)
            if basis is not None:
                args.append(f"flexBasis = {basis:.1f}")
            flex_wrap = flex_wrap_value(style)
            if flex_wrap == "wrap":
                args.append("flexWrap = 1")
            elif flex_wrap == "wrap-reverse":
                args.append("flexWrap = 2")
            if display == "flex" and flex_direction(style).endswith("-reverse"):
                args.append("reverse = true")
            overflow_wrap = style.get("overflow-wrap", "").strip().lower()
            if overflow_wrap in {"break-word", "anywhere"}:
                args.append(f"overflowWrap = {1 if overflow_wrap == 'break-word' else 2}")
            word_break = style.get("word-break", "").strip().lower()
            if word_break == "break-all":
                args.append("wordBreak = 1")
            elif word_break == "keep-all":
                args.append("wordBreak = 2")
            z_raw = style.get("z-index", "").strip()
            if re.fullmatch(r"-?[0-9]+", z_raw):
                args.append(f"zIndex = {int(z_raw)}")
            position = style.get("position")
            def inset_basis(side: str, fixed: bool = False) -> float | None:
                horizontal = side in {"left", "right"}
                if fixed:
                    return self.width if horizontal else self.height
                basis = available if horizontal else available_height
                if basis is None and isinstance(element.parent, Element) and element.parent is not None:
                    parent_style = declared_style(element.parent, rules, variables, self.width,
                                                  self.unsupported, "style.css")
                    basis = first_length(parent_style, "width" if horizontal else "height")
                return basis
            if position == "sticky":
                args.append("position = 2")
                args.append(f"top = {first_length(style, 'top') or 0.0:.1f}")
            elif position == "relative":
                args.append("position = 3")
                positioned = {side: parse_length(style.get(side, "").strip(), inset_basis(side))
                              for side in ("left", "top", "right", "bottom")}
                if style.get("inset") and all(value is None for value in positioned.values()):
                    top, right, bottom, left = box_edges(style, "inset")
                    positioned.update(top=top, right=right, bottom=bottom, left=left)
                fixed = style.get("position", "").strip() == "fixed"
                for side in ("left", "top", "right", "bottom"):
                    raw = style.get(side, "").strip()
                    if not raw.endswith("%"):
                        continue
                    basis = (self.width if fixed else available) if side in {"left", "right"} else (
                        self.height if fixed else available_height)
                    if basis is None and isinstance(element.parent, Element):
                        parent_style = declared_style(element.parent, rules, variables, self.width, self.unsupported, "style.css")
                        basis = first_length(parent_style, "width" if side in {"left", "right"} else "height")
                    if basis is not None:
                        try:
                            positioned[side] = basis * float(raw[:-1]) / 100.0
                        except ValueError:
                            pass
                for side in ("left", "top", "right", "bottom"):
                    value = positioned[side]
                    if value is not None:
                        args.append(f"{side} = {value:.1f}")
            elif position in {"absolute", "fixed"}:
                args.append("position = 4" if position == "fixed" else "position = 1")
                if width is None and display == "flex" and flex_direction(style) == "row":
                    child_styles = [declared_style(child, rules, variables, self.width, self.unsupported, "style.css")
                                    for child in element.children if isinstance(child, Element)]
                    child_widths = [first_length(child_style, "width") for child_style in child_styles]
                    child_heights = [first_length(child_style, "height") for child_style in child_styles]
                    if child_styles and all(value is not None for value in child_widths):
                        gap_value = gap_length(style, "row")
                        pad_left, _, pad_right, _ = box_edges(style, "padding")
                        width = sum(child_widths) + gap_value * (len(child_widths) - 1) + pad_left + pad_right
                        args.append(f"width = {width:.1f}")
                        if height is None and all(value is not None for value in child_heights):
                            pad_top, _, pad_bottom, _ = box_edges(style, "padding")
                            height = max(child_heights) + pad_top + pad_bottom
                            args.append(f"height = {height:.1f}")
                positioned = {side: parse_length(style.get(side, "").strip(), inset_basis(side, position == "fixed"))
                              for side in ("left", "top", "right", "bottom")}
                if style.get("inset") and all(value is None for value in positioned.values()):
                    top, right, bottom, left = box_edges(style, "inset")
                    positioned.update(top=top, right=right, bottom=bottom, left=left)
                fixed = position == "fixed"
                for side in ("left", "top", "right", "bottom"):
                    raw = style.get(side, "").strip()
                    if not raw.endswith("%"):
                        continue
                    basis = (self.width if fixed and side in {"left", "right"} else
                             self.height if fixed else
                             available if side in {"left", "right"} else available_height)
                    if basis is None and isinstance(element.parent, Element) and element.parent is not None:
                        parent_style = declared_style(element.parent, rules, variables, self.width, self.unsupported, "style.css")
                        basis = first_length(parent_style, "width" if side in {"left", "right"} else "height")
                    if basis is not None:
                        try:
                            positioned[side] = basis * float(raw[:-1]) / 100.0
                        except ValueError:
                            pass
                if positioned.get("top") is None and positioned.get("bottom") is None and style.get("position") == "absolute" and isinstance(element.parent, Element) and element.parent is not None:
                    parent_style = declared_style(element.parent, rules, variables, self.width, self.unsupported, "style.css")
                    parent_height = first_length(parent_style, "height") or self.layout_heights.get(id(element.parent))
                    if parent_height is not None and height is not None:
                        args.append(f"top = {max((parent_height - height) * 0.5, 0.0):.1f}")
                # A float keeps its right inset: the engine measures it from the padding box, while
                # this conversion measures from the content width and would miss the padding.
                if (positioned.get("left") is None and positioned.get("right") is not None and width is not None
                        and style.get("float", "").strip().lower() not in {"left", "right"}):
                    pw = available if available is not None and available > width else (self.layout_widths.get(id(element.parent)) or self.width)
                    positioned["left"] = max(pw - width - positioned["right"], 0.0)
                    positioned["right"] = None
                shift = transform_plan(style, width, height).offsets
                placed: set[str] = set()
                for side in ("left", "top", "right", "bottom"):
                    value = positioned[side]
                    if value is not None:
                        if side in ("left", "top"):
                            placed.add(side)
                            value += shift[0] if side == "left" else shift[1]
                        args.append(f"{side} = {value:.1f}")
                args.extend(absolute_shift_args(shift, "left" in placed, "top" in placed))

            return args

        if (tag in INLINE_TEXT and not direct_text(element, False).strip()
                and not any(isinstance(child, Element) for child in element.children)
                and (first_length(style, "width") or first_length(style, "height"))):
            tag = "div"  # an empty span with a box is a block box, so its borders survive
        if tag in INLINE_TEXT:
            block_inline = [child for child in element.children
                            if isinstance(child, Element) and child.tag in {"strong", "small"}]
            if block_inline:
                parts = [self.emit(child, rules, variables, depth + 1, available) for child in block_inline]
                parts = [part for part in parts if part]
                if parts:
                    return f'column(key = "{key}", gap = 0.0, children = [{", ".join(parts)}])'
            value, spans = self.text_runs(element, style, size, preserve, rules, variables, split=False)[0]
            if value:
                avatar_w = first_length(style, "width")
                avatar_h = first_length(style, "height")
                avatar_fill = background(style, self.unsupported, "style.css", element.line)
                if avatar_fill is None:
                    shades = re.findall(r"#[0-9a-fA-F]{6}", style.get("background", ""))
                    if shades:
                        channels = [tuple(int(shade[i:i + 2], 16) for i in (1, 3, 5)) for shade in shades]
                        mean = tuple(sum(channel[j] for channel in channels) // len(channels) for j in range(3))
                        avatar_fill = (mean[0] << 24) | (mean[1] << 16) | (mean[2] << 8) | 0xFF
                avatar_radius = radius_length(style, width, height)
                if "50%" in style.get("border-radius", "") and avatar_w and avatar_h:
                    avatar_radius = min(avatar_w, avatar_h) * 0.5
                if ("avatar" in element.classes() or "team-avatar" in element.classes()) and avatar_w and avatar_h:
                    avatar_args = [f'"{self.escape(value)}"', f'key = "{key}"', f"size = {size:.1f}",
                                   f"width = {avatar_w:.1f}", f"height = {avatar_h:.1f}", "textAlign = 1",
                                   "lineHeight = 1.0",
                                   f"paddingTop = {max((avatar_h - size) * 0.5, 0.0):.1f}"]
                    if ink is not None:
                        avatar_args.append(f"textColor = {self.color_literal(ink)}")
                    if avatar_fill is not None:
                        avatar_args.append(f"fillColor = {self.color_literal(avatar_fill)}")
                    if avatar_radius:
                        avatar_args.append(f"radius = {avatar_radius:.1f}")
                    for label, edge in zip(("marginTop", "marginRight", "marginBottom", "marginLeft"),
                                           margin_edges(style, available)):
                        if edge:
                            avatar_args.append(f"{label} = {edge:.1f}")
                    return avatar_status(element, key, avatar_w, avatar_h, avatar_radius,
                                         f"text({', '.join(avatar_args)})")
                args = [f'"{self.escape(value)}"', f'key = "{key}"', f"size = {size:.1f}"]
                if ink is not None:
                    args.append(f"textColor = {self.color_literal(ink)}")
                if spans:
                    args.append(self.text_spans_arg(spans))
                if fill is not None:
                    args.append(f"fillColor = {self.color_literal(fill)}")
                if radius:
                    args.append(f"radius = {radius:.1f}")
                top, right, bottom, left = padding_edges(style, available)
                for label, edge in (("paddingTop", top), ("paddingRight", right),
                                    ("paddingBottom", bottom), ("paddingLeft", left)):
                    if edge:
                        args.append(f"{label} = {edge:.1f}")
                sides_set = any(border_side(style, side) for side in ("left", "top", "right", "bottom"))
                if border_width:
                    args.append(f"borderWidth = {border_width:.1f}")
                    self.add_border_style(args, style)
                    if border_color is not None:
                        args.append(f"borderColor = {self.color_literal(border_color)}")
                if sides_set:
                    if border_width:
                        side_default = border_color or 0
                    else:
                        side_default = default_side_color(style, border_color or 0)
                        args.append(f"borderColor = {self.color_literal(side_default)}")
                    self.add_side_border_args(args, style, side_default)
                for label, edge in zip(("marginTop", "marginRight", "marginBottom", "marginLeft"),
                                       margin_edges(style, available)):
                    if edge:
                        args.append(f"{label} = {edge:.1f}")
                if element.tag not in ATOMIC_INLINE_TAGS and self.is_flow_atom(element, rules, variables):
                    # An inline-level box keeps its declared width and height. Its fill, radius and padding
                    # cover that box, and its text sits inside it.
                    for label, value in (("width", first_length(style, "width")),
                                         ("height", first_length(style, "height"))):
                        if value:
                            args.append(f"{label} = {value:.1f}")
                # A positioned span keeps its box offsets: the text builder takes the same
                # position and inset arguments a box does, so relative insets move the leaf.
                if style.get("position", "").strip() in {"relative", "absolute", "fixed"}:
                    args.extend(self.box_position_args(style, available, available_height))
                self.add_text_style(args, style, size, item_shrink, min_height)
                self.add_hover_text(args, element, rules, variables)
                self.add_active_text(args, element, rules, variables)
                args.extend(self.text_wrap_args(element))
                return f"text({', '.join(args)})"
            if tag == "span":
                svg_parts = [self.emit(child, rules, variables, depth + 1, available)
                             for child in element.children
                             if isinstance(child, Element) and child.tag == "svg"]
                svg_parts = [part for part in svg_parts if part]
                if len(svg_parts) == 1:
                    return svg_parts[0]
                if svg_parts:
                    return f'row(key = "{key}", gap = 0.0, children = [{", ".join(svg_parts)}])'
                cover_w = first_length(style, "width") or width
                cover_h = first_length(style, "height") or height
                cover_fill = background(style, self.unsupported, "style.css", element.line)
                if cover_fill is None:
                    shades = re.findall(r"#[0-9a-fA-F]{6}", style.get("background", ""))
                    if shades:
                        channels = [tuple(int(shade[i:i + 2], 16) for i in (1, 3, 5)) for shade in shades]
                        mean = tuple(sum(channel[j] for channel in channels) // len(channels) for j in range(3))
                        cover_fill = (mean[0] << 24) | (mean[1] << 16) | (mean[2] << 8) | 0xFF
                cover_radius = first_length(style, "border-radius") or 0.0
                grad = gradient(style)
                if cover_w and cover_h and (cover_fill is not None or grad is not None):
                    cover_args = [f'key = "{key}"', f"width = {cover_w:.1f}", f"height = {cover_h:.1f}",
                                  "shrink = 0", f"radius = {cover_radius:.1f}"]
                    if cover_fill is not None:
                        cover_args.append(f"fillColor = {self.color_literal(cover_fill)}")
                    if grad is not None:
                        cover_args.extend([f"gradientA = 0x{grad[0]:08X}", f"gradientB = 0x{grad[1]:08X}",
                                           f"gradientMode = {grad[2]}", f"gradientAngle = {grad[3]:.1f}"])
                    return f'box({", ".join(cover_args)})' 
            return ""

        if tag in {"h1", "h2", "h3", "h4", "h5", "h6", "p", "pre"}:
            if self.has_flow_content(element, rules, variables) and display not in LAYOUT_DISPLAYS:
                extra = [f"{label} = {value:.1f}" for label, value in
                         zip(("marginTop", "marginRight", "marginBottom", "marginLeft"), margins) if value]
                self.report_flow_box(element, style)
                return self.emit_inline_flow(element, rules, variables, depth, available, style, size, ink, key,
                                             preserve, extra)
            return self.text_block_node(element, key, style, size, ink, preserve, rules, variables,
                                        width=width, available=available, item_shrink=item_shrink,
                                        min_height=min_height, margins=margins,
                                        heading=tag in {"h1", "h2", "h3", "h4", "h5", "h6"})

        if tag in {"td", "th"}:
            value, spans = self.text_runs(element, style, size, preserve, rules, variables, split=False)[0]
            args = [f'"{self.escape(value)}"', f'key = "{key}"', f"size = {size:.1f}"]
            if ink is not None:
                args.append(f"textColor = {self.color_literal(ink)}")
            if spans:
                args.append(self.text_spans_arg(spans))
            if width is not None:
                args.append(f"width = {width:.1f}")
            self.add_text_style(args, style, size, item_shrink, min_height)
            self.add_hover_text(args, element, rules, variables)
            self.add_active_text(args, element, rules, variables)
            self.add_text_overflow(args, style, element, width if width is not None else available)
            args.extend(self.text_wrap_args(element))
            return f"text({', '.join(args)})"

        if tag == "button":
            def has_rich(node: Element) -> bool:
                svg_children = sum(1 for child in node.children
                                   if isinstance(child, Element) and child.tag == "svg")
                return (svg_children >= 1 and bool(direct_text(node, False))) or svg_children >= 2 or any(
                    isinstance(child, Element) and
                    (child.tag in {"strong", "small", "span"} or has_rich(child))
                    for child in node.children)
            if has_rich(element):
                message = 0
                if self.live:
                    self.live_next_message += 1
                    message = self.live_next_message
                    self.live_messages.append((message, key))
                rich_children = []
                element_children = [child for child in element.children if isinstance(child, Element)]
                for child in element.children:
                    if not isinstance(child, Element):
                        label_text = self.text_transform(child.strip(), style)
                        if label_text:
                            label_args = [f'"{self.escape(label_text)}"', f'key = "{key}-label"',
                                          f"size = {size:.1f}"]
                            if ink is not None:
                                label_args.append(f"textColor = {self.color_literal(ink)}")
                            self.add_text_style(label_args, style, size, shrink=0)
                            self.add_hover_text(label_args, element, rules, variables)
                            self.add_active_text(label_args, element, rules, variables)
                            rich_children.append(f"text({', '.join(label_args)})")
                        continue
                    if (child.tag == "svg" and element_children and child is element_children[-1]
                            and len(rich_children) > 1):
                        rich_children.append(f'box(key = "{key}-spacer", grow = 1.0, minWidth = 0.0)')
                    if child.tag == "svg":
                        rich_children.append(self.emit(child, rules, variables, depth + 1, width))
                    elif child.tag == "span" and any(isinstance(grand, Element) and grand.tag == "svg" for grand in child.children) and not direct_text(child, preserve):
                        grand = next(grand for grand in child.children if isinstance(grand, Element) and grand.tag == "svg")
                        rich_children.append(self.emit(grand, rules, variables, depth + 1, width))
                    else:
                        rich_children.append(self.emit(child, rules, variables, depth + 1, width))
                rich_children = [item for item in rich_children if item]
                if rich_children:
                    args = common()
                    args.extend([f'key = "{key}"', f'msg = {message}', 'role = "button"',
                                 f'label = "{self.escape(descendant_text(element) or element.attr("aria-label") or "Button")}"', 'align = 2'])
                    has_spacer = any("key = \"" + key + "-spacer\"" in child for child in rich_children)
                    if not has_spacer:
                        justify = {"flex-start": 1, "start": 1, "center": 2, "flex-end": 3, "end": 3,
                                   "space-between": 4, "space-around": 5, "space-evenly": 6}.get(
                            style.get("justify-content", "").strip(), 0)
                        if justify:
                            args.append(f"justify = {justify}")
                    return f'row({", ".join(args)}, children = [{", ".join(rich_children)}])'
            visible_label = direct_text(element, preserve) or descendant_text(element)
            value = self.text_transform(visible_label or element.attr("aria-label") or element.attr("value") or "Button", style)
            svg_children = [child for child in element.children if isinstance(child, Element) and child.tag == "svg"]
            if svg_children:
                message = 0
                if self.live:
                    self.live_next_message += 1
                    message = self.live_next_message
                    self.live_messages.append((message, key))
                icon_expr = self.emit(svg_children[0], rules, variables, depth + 1, width)
                visible = direct_text(element, preserve)
                row_children = [icon_expr]
                if visible:
                    label_args = [f'"{self.escape(visible)}"', f'key = "{key}-label"', f"size = {size:.1f}",
                                  f"textColor = {self.color_literal(ink or 0xFFFFFFFF)}"]
                    self.add_hover_text(label_args, element, rules, variables)
                    self.add_active_text(label_args, element, rules, variables)
                    row_children.append(f"text({', '.join(label_args)})")
                args = common()
                args.extend([f'key = "{key}"', f'msg = {message}', 'role = "button"', f'label = "{self.escape(value)}"', 'align = 2'])
                direction = flex_direction(style)
                builder = "column" if direction.startswith("column") else "row"
                return f'{builder}({", ".join(args)}, children = [{", ".join(row_children)}])'

            message = 0
            if self.live:
                self.live_next_message += 1
                message = self.live_next_message
                self.live_messages.append((message, key))
            args = [f'"{self.escape(value)}"', f"msg = {message}", f'key = "{key}"', f"fontSize = {size:.1f}"]
            args.append(f"shrink = {kes_double(item_shrink)}")
            if explicit_min_zero:
                set_named_arg(args, "minHeight", "-2.0")
            elif min_height:
                set_named_arg(args, "minHeight", f"{kes_double(min_height)}")
            if style.get("font-weight"):
                args.append(f"fontWeight = {float(style.get('font-weight')):.0f}")
            title = element.attr("title")
            if title:
                args.append(f'tooltip = "{self.escape(title)}"')
            add_opacity_arg(args, style)
            if pad and len(set(edges)) == 1:
                args.append(f"padding = {pad:.1f}")
            elif any(edges):
                labels = ("paddingTop", "paddingRight", "paddingBottom", "paddingLeft")
                for label, edge in zip(labels, edges):
                    if edge:
                        args.append(f"{label} = {edge:.1f}")
            if any(margins):
                labels = ("marginTop", "marginRight", "marginBottom", "marginLeft")
                for label, edge in zip(labels, margins):
                    if edge:
                        args.append(f"{label} = {edge:.1f}")
            args.extend(self.base_transform_args(transform_plan(style, width, height), element, style,
                                                 absolute=style.get("position", "").strip() in {"absolute", "fixed"}))
            if fill is not None:
                args.append(f"fillColor = {self.color_literal(fill)}")
            if ink is not None:
                args.append(f"textColor = {self.color_literal(ink)}")
            if radius:
                args.append(f"radius = {radius:.1f}")
            if width is not None:
                args.append(f"width = {width:.1f}")
            if height is not None:
                args.append(f"height = {height:.1f}")
            sides = [border_side(style, "left"), border_side(style, "top"),
                     border_side(style, "right"), border_side(style, "bottom")]
            side_color = border_color
            if any(sides):
                side_color = (border_side_color(style, "top") or
                              border_side_color(style, "right") or
                              border_side_color(style, "bottom") or
                              border_side_color(style, "left") or border_color)
            ua_border = (not border_width and not any(sides)
                         and "border" not in style.values and "border-width" not in style.values)
            if ua_border:
                args.extend(["borderSideLeft = 2.0", "borderSideTop = 2.0",
                             "borderSideRight = 2.0", "borderSideBottom = 2.0",
                             "borderColor = 0x545454FF",
                             "borderLeftColor = 0x545454FF", "borderTopColor = 0x545454FF",
                             "borderRightColor = 0x000000FF", "borderBottomColor = 0x000000FF"])
            if border_width:
                args.append(f"borderWidth = {border_width:.1f}")
                self.add_border_style(args, style)
            if border_width or any(sides):
                args.append(f"borderColor = {self.color_literal(side_color)}")
            if any(sides):
                self.add_side_border_args(args, style, side_color)
            grad = gradient(style)
            if grad is not None:
                args.append(f"gradientA = 0x{grad[0]:08X}")
                args.append(f"gradientB = 0x{grad[1]:08X}")
                args.append(f"gradientMode = {grad[2]}")
                angle = grad[3] % 360.0
                args.append(f"gradientAngle = {angle:.1f}")
            self.add_shadow_args(args, style)
            hover_state = state_visual_args(element, rules, variables, ":hover", "hover", self.unsupported)
            active_state = state_visual_args(element, rules, variables, ":active", "active", self.unsupported)
            for item in hover_state + active_state:
                if item.startswith("hoverFillColor = ") or item.startswith("activeFillColor = "):
                    name, raw = item.split(" = ", 1)
                    args.append(f"{name} = {self.color_literal(int(raw, 16))}")
                else:
                    args.append(item)
            if hover_state or active_state:
                timing = transition_timing(style)
                if timing is not None and timing[0] > 0:
                    args.append(f"transitionMs = {timing[0]:.1f}")
                    if timing[1] > 0:
                        args.append(f"transitionDelayMs = {timing[1]:.1f}")
                    args.append(f"transitionEasing = {timing[2]}")
                    if timing[3] is not None:
                        for label, value in zip(("transitionBezierX1", "transitionBezierY1",
                                                 "transitionBezierX2", "transitionBezierY2"), timing[3]):
                            args.append(f"{label} = {value:.4f}")
                    if timing[4] is not None:
                        args.append(f"transitionSteps = {timing[4][0]}")
                        args.append(f"transitionStepsJump = {timing[4][1]}")
                    if not transition_covers_fill(style):
                        args.append("transitionFill = false")
                    if not transition_covers(style, ("opacity",)):
                        args.append("transitionOpacity = false")
                    if not transition_covers(style, ("border-radius", "radius")):
                        args.append("transitionRadius = false")
                    if not transition_covers(style, LAYOUT_TRANSITION_PROPERTIES):
                        args.append("transitionLayout = false")
                    if not transition_covers(style, TRANSFORM_TRANSITION_PROPERTIES):
                        args.append("transitionTransform = false")
                    if not transition_covers(style, BASIS_TRANSITION_PROPERTIES):
                        args.append("transitionBasis = false")
                    if not transition_covers(style, ("box-shadow", "shadow")):
                        args.append("transitionShadow = false")
            family = style.get("font-family", "")
            family_index = self.font_family_for(family, numeric_weight(style.get("font-weight", "400"), 400), italic_of(style))
            if family_index:
                args.append(f"fontFamily = {family_index}")
            elif tag == "button" and not family:
                args.append("fontFamily = 3")
            if ("italic" in (style.get("font-style", "") + " " + style.get("font", "")).lower()
                    or "oblique" in (style.get("font-style", "") + " " + style.get("font", "")).lower()):
                args.append("italic = true")
            # The engine sizes a button from its label and padding, as a browser does. A width
            # measured here with PIL hints each glyph to whole pixels and comes out wider.
            grow, _, _ = flex_components(style)
            if grow or "flex-grow" in style.values or "flex" in style.values:
                args.append(f"grow = {grow:.1f}")
            args.extend(focus_visual_args(element, rules, variables, self.unsupported))
            return f"button({', '.join(args)})"

        if tag in {"input", "textarea"}:
            if tag == "input" and element.attr("type") == "range":
                return self.emit_range(element, rules, variables)
            input_type = (element.attr("type") or "text").lower()
            if tag == "input" and input_type == "hidden":
                return ""
            if tag == "input" and input_type in {"checkbox", "radio"}:
                return self.emit_check_control(element, rules, variables)
            if tag == "input" and input_type in {"submit", "reset", "button"}:
                return self.emit_input_button(element, rules, variables, input_type)
            if tag == "input" and input_type in {"color", "file"}:
                return self.emit_input_stub(element, rules, variables, input_type)
            if tag == "input" and input_type in INPUT_TYPES_AS_TEXT:
                self.unsupported.append(("index.html", element.line, f'<input type="{input_type}">',
                                         "input type is converted as a text field; its own editing rules are not applied",
                                         "approximated"))
            placeholder_text = element.attr("placeholder") or ""
            value_text = element.attr("value") or descendant_text(element).removeprefix("\n")
            # A textarea is a multiline input: it takes the same colours, border and padding as a text field.
            text_input = True
            font_family = 0
            pad_left = pad_right = 0.0
            if text_input:
                if not style.get("font-size") and not style.get("font"):
                    size = 13.3333
                if not style.get("font-family") and not style.get("font"):
                    font_family = 3
                if fill is None and not any(key in style.values for key in ("background", "background-color")):
                    fill = 0xFFFFFFFF
                if ink is None and "color" not in style.values:
                    ink = 0x000000FF
                if (not border_width and not style.get("border")
                        and "border-width" not in style.values and "border-style" not in style.values):
                    border_width = 1.0
                    border_color = 0x7D7D7DFF
                if width is None and not style.get("width", "").strip().endswith("%") and not style.get("width"):
                    try:
                        characters = max(float(element.attr("cols" if tag == "textarea" else "size") or 20), 1.0)
                    except ValueError:
                        characters = 20.0
                    width = 0.55 * size * characters
                if height is None and not style.get("height"):
                    rows = 2.0
                    if tag == "textarea":
                        try:
                            rows = max(float(element.attr("rows") or 2), 1.0)
                        except ValueError:
                            rows = 2.0
                    height = round(size * 1.6125 * rows * 2.0) / 2.0
                pad_left, _, pad_right, _ = padding_edges(style, available)
                if "padding" not in style.values and not any(
                        f"padding-{side}" in style.values for side in ("left", "right")):
                    pad_left = pad_right = 2.0
            args = [f'"{self.escape(value_text)}"', f'key = "{key}"']
            if tag == "textarea":
                args.append("multiline = true")
            if placeholder_text:
                args.append(f'placeholderText = "{self.escape(placeholder_text)}"')
            aria_label = element.attr("aria-label") or ""
            if aria_label:
                args.append(f'label = "{self.escape(aria_label)}"')
            args.append(f"shrink = {kes_double(item_shrink)}")
            if explicit_min_zero:
                set_named_arg(args, "minHeight", "-2.0")
            elif min_height:
                set_named_arg(args, "minHeight", f"{kes_double(min_height)}")
            if style.get("font-weight"):
                args.append(f"fontWeight = {float(style.get('font-weight')):.0f}")
            title = element.attr("title")
            if title:
                args.append(f'tooltip = "{self.escape(title)}"')
            percent_width = style.get("width", "").strip().endswith("%")
            if width is not None and not percent_width:
                args.append(f"width = {width:.1f}")
            elif percent_width:
                args.append("grow = 1.0")
                args.append("minWidth = 0.0")
            if height is not None:
                args.append(f"height = {height:.1f}")
            else:
                set_named_arg(args, "minHeight", f"{max(size * 1.45, 16.0):.1f}")
            if fill is not None:
                args.append(f"fillColor = {self.color_literal(fill)}")
            if border_width:
                args.append(f"borderWidth = {border_width:.2f}")
                self.add_border_style(args, style)
                args.append(f"borderColor = {self.color_literal(border_color or 0x00000000)}")
            if ink is not None:
                args.append(f"textColor = {self.color_literal(ink)}")
            if radius:
                args.append(f"radius = {radius:.1f}")
            args.extend(focus_visual_args(element, rules, variables, self.unsupported))
            placeholder_style = state_style(element, rules, variables, "::placeholder", self.unsupported)
            if placeholder_style.get("color"):
                parsed = parse_color(placeholder_style.get("color").split()[0])
                if parsed is not None:
                    args.append(f"placeholderColor = 0x{parsed:08X}")
            elif text_input:
                args.append("placeholderColor = 0x757575FF")
            if "autofocus" in element.attrs:
                args.append("autofocus = true")
            if "outline:none" in re.sub(r"\s+", "", style.get("outline", "")) or style.get("outline", "").strip() == "none":
                args.append("noFocusRing = true")
            args.append(f"fontSize = {size:.1f}")
            if tag == "input" and input_type == "password":
                args.append("secure = true")
            if font_family:
                args.append(f"fontFamily = {font_family}")
            if pad_left:
                args.append(f"paddingLeft = {pad_left:.1f}")
            if pad_right:
                args.append(f"paddingRight = {pad_right:.1f}")
            add_opacity_arg(args, style)
            if ("italic" in (style.get("font-style", "") + " " + style.get("font", "")).lower()
                    or "oblique" in (style.get("font-style", "") + " " + style.get("font", "")).lower()):
                args.append("italic = true")
            return f"input({', '.join(args)})"

        if tag == "img":
            src = element.attr("src")
            if not src:
                return ""
            if element.attr("srcset"):
                self.unsupported.append(("index.html", element.line, "<img srcset>",
                                         "srcset is ignored; src is used", "approximated"))
            if src.startswith("data:"):
                decoded = decode_data_image(src)
                if decoded is None:
                    self.unsupported.append(("index.html", element.line, "<img src=data:...>",
                                             "data URL is not a base64 image", "skipped"))
                    return ""
                suffix, payload = decoded
                digest = hashlib.sha1(payload).hexdigest()[:12]
                data_dir = self.out / "data-images"
                data_dir.mkdir(parents=True, exist_ok=True)
                source_asset = data_dir / f"{digest}{suffix}"
                source_asset.write_bytes(payload)
                src = source_asset.name
            else:
                source_asset = (self.source / src).resolve()
            if not source_asset.exists():
                self.unsupported.append(("index.html", element.line, f"<img src={src}>", "missing asset", "skipped"))
                return ""
            if not self.filter_chain:
                # Under a filter, filter_raster_asset reads the original file and writes its own PNG.
                source_asset, src = self.engine_readable(source_asset, src, element.line, f"<img src={src}>")
            if (self.filter_chain and source_asset.suffix.lower() != ".svg" and
                    not is_raster_asset(source_asset)):
                detail = "non-SVG image"
                self.unsupported.append(
                    ("index.html", element.line, f"<img src={src}>",
                     f"{detail} under a CSS filter cannot be transformed exactly",
                     "skipped rather than painted unfiltered"))
                return ""
            if (self.filter_chain and is_raster_asset(source_asset) and
                    source_asset.suffix.lower() != ".svg"):
                # Preprocess the pixels once; the element box, size and layout
                # below stay exactly as for an unfiltered image. Undecodable
                # bytes are reported by the filter path, which draws a transparent
                # placeholder rather than the engine's own.
                dest = self.filtered_raster_copy(
                    source_asset, element.line, f"<img src={src}>")
            else:
                if (source_asset.suffix.lower() in ENGINE_IMAGE_SUFFIXES and is_raster_asset(source_asset)
                        and not raster_decodes(source_asset)):
                    self.unsupported.append(("index.html", element.line, f"<img src={src}>",
                                             "image bytes do not decode; the engine draws a placeholder",
                                             "placeholder"))
                asset_name = self.filtered_asset_name(Path(src).name, key)
                dest_rel = Path("evidence/S2/generated") / self.source.name / "assets" / asset_name
                dest = ROOT / dest_rel
                dest.parent.mkdir(parents=True, exist_ok=True)
                if source_asset.suffix.lower() == ".svg":
                    image_parser = TreeParser()
                    image_parser.feed(source_asset.read_text(encoding="utf-8"))
                    svg_root = next((child for child in image_parser.root.children
                                     if isinstance(child, Element) and child.tag.lower() == "svg"), None)
                    if svg_root is not None:
                        symbols = svg_symbol_table(svg_root)
                        self.report_svg_gaps(svg_root, src, symbols)
                        dest.write_text(serialize_svg(svg_root, "#ffffff", decorate=False, raster_scale=2.0,
                                                      symbols=symbols, filter_ops=self.filter_chain or None),
                                        encoding="utf-8")
                    elif self.filter_chain:
                        self.unsupported.append(
                            ("index.html", element.line, f"<img src={src}>",
                             "SVG image under a CSS filter could not be parsed for colour transformation",
                             "skipped rather than painted unfiltered"))
                        return ""
                    else:
                        shutil.copyfile(source_asset, dest)
                else:
                    shutil.copyfile(source_asset, dest)
            rel = os.path.relpath(dest, ROOT)
            args = [f'key = "{key}"', f'path = "{self.escape(rel)}"']
            args.append(f"shrink = {kes_double(item_shrink)}")
            if explicit_min_zero:
                set_named_arg(args, "minHeight", "-2.0")
            elif min_height:
                set_named_arg(args, "minHeight", f"{kes_double(min_height)}")
            if width is None and available is not None and available > 0:
                width = available
            if width is not None:
                args.append(f"width = {width:.1f}")
            if height is not None:
                args.append(f"height = {height:.1f}")
            image_ratio = aspect_ratio_value(style)
            if image_ratio and height is None:
                args.append(f"aspectRatio = {image_ratio:.4f}")
            object_fit = style.get("object-fit", "").strip().lower()
            fit_mode = {"fill": 2, "contain": 0, "cover": 1, "none": 3, "scale-down": 4}.get(object_fit, 2)
            if fit_mode == 2 and svg_preserves_aspect(source_asset):
                # An SVG replaced element keeps its own preserveAspectRatio, so
                # the default object-fit: fill is contain for the drawn content.
                fit_mode = 0
            if object_fit and object_fit not in {"fill", "contain", "cover", "none", "scale-down"}:
                self.unsupported.append(("style.css", element.line, f"object-fit: {object_fit}",
                                         "unsupported object-fit", "fill"))
            args.append(f"fit = {fit_mode}")
            position = style.get("object-position", "").strip().lower()
            if position:
                tokens = position.split()
                def position_axis(token: str) -> float:
                    return {"left": 0.0, "top": 0.0, "center": 0.5, "right": 1.0, "bottom": 1.0}.get(
                        token, float(token[:-1]) / 100.0 if token.endswith("%") else 0.5)
                if len(tokens) == 1:
                    if tokens[0] in {"top", "bottom"}:
                        px, py = 0.5, position_axis(tokens[0])
                    else:
                        px, py = position_axis(tokens[0]), 0.5
                elif tokens[0] in {"top", "bottom"} and tokens[1] in {"left", "right"}:
                    px, py = position_axis(tokens[1]), position_axis(tokens[0])
                else:
                    px = position_axis(tokens[0])
                    py = position_axis(tokens[1])
                if px != 0.5:
                    args.append(f"objectPositionX = {px:.4f}")
                if py != 0.5:
                    args.append(f"objectPositionY = {py:.4f}")
            image_label = element.attr("alt") or element.attr("aria-label") or ""
            decorative = (element.attr("aria-hidden") or "").lower() == "true" or (
                "alt" in element.attrs and not element.attr("alt").strip())
            if not decorative:
                args.append('role = "image"')
                if image_label:
                    args.append(f'label = "{self.escape(image_label)}"')
            image_border, image_border_color = border(style, self.unsupported, "style.css", element.line)
            image_percent = percent_radius(style) if image_border == 0 else None
            image_radius = first_length(style, "border-radius") or 0.0
            if image_percent is not None:
                args.extend([f"radiusPercentX = {image_percent[0]:.4f}",
                             f"radiusPercentY = {image_percent[1]:.4f}"])
            elif image_radius:
                args.append(f"radius = {image_radius:.1f}")
            if image_border:
                args.append(f"borderWidth = {image_border:.1f}")
                if image_border_color is not None:
                    args.append(f"borderColor = 0x{image_border_color:08X}")
            add_opacity_arg(args, style)
            image_fill = background(style, self.unsupported, "style.css", element.line)
            if image_fill is not None:
                args.append(f"fillColor = 0x{image_fill:08X}")
            image_node = f"image({', '.join(args)})"
            margins = box_edges(style, "margin")
            css_position = style.get("position", "").strip()
            if any(margins) or css_position in {"relative", "absolute", "fixed"}:
                wrapper = [f'key = "{key}"']
                if width is not None:
                    wrapper.append(f"width = {width:.1f}")
                if height is not None:
                    wrapper.append(f"height = {height:.1f}")
                if css_position in {"relative", "absolute", "fixed"}:
                    wrapper.extend(self.box_position_args(style, available, available_height))
                for label, edge in zip(("marginTop", "marginRight", "marginBottom", "marginLeft"), margins):
                    if edge:
                        wrapper.append(f"{label} = {edge:.1f}")
                image_node = image_node.replace(f'key = "{key}"', f'key = "{key}-image"', 1)
                wrapper.append(f"children = [{image_node}]")
                return f"box({', '.join(wrapper)})"
            return image_node

        if tag == "time":
            value = direct_text(element, preserve)
            return f'text("{self.escape(value)}", key = "{key}", size = {size:.1f}, textColor = {self.color_literal(ink or 0xFFFFFFFF)}, shrink = 0)'

        if tag == "a":
            value, spans = self.text_runs(element, style, size, preserve, rules, variables, split=False)[0]
            svg_parts = [self.emit(child, rules, variables, depth + 1, available)
                         for child in element.children
                         if isinstance(child, Element) and child.tag == "svg"]
            svg_parts = [part for part in svg_parts if part]
            if not value and svg_parts:
                if len(svg_parts) == 1:
                    return svg_parts[0]
                return f'row(key = "{key}", gap = 0.0, children = [{", ".join(svg_parts)}])'
            value = value or element.attr("href")
            link_args = [f'"{self.escape(value)}"', f'key = "{key}"', f"size = {size:.1f}"]
            if ink is not None:
                link_args.append(f"textColor = {self.color_literal(ink)}")
            if spans:
                link_args.append(self.text_spans_arg(spans))
            self.add_text_style(link_args, style, size, item_shrink, min_height)
            if element.attr("href").strip():
                # Without an href, an anchor is a placeholder, not a link, as in browsers.
                link_args.append('role = "link"')
            self.add_hover_text(link_args, element, rules, variables)
            self.add_active_text(link_args, element, rules, variables)
            text_call = f"text({', '.join(link_args)})"
            message = self.link_message(element, key)
            if message is None:
                return text_call
            return (f'row(key = "{key}-link", msg = {message}, role = "link", cursor = 1, '
                    f'children = [{text_call}])')

        if tag == "select":
            return self.emit_select(element, rules, variables)
        if tag == "label":
            control = self.wrapped_control(element)
            if control is not None:
                return self.emit_label_control(element, control, rules, variables)
        if tag in OUTSIDE_CONTAINER_TAGS and tag not in {"details", "summary"}:
            self.unsupported.append(("index.html", element.line, f"<{tag}>", "tag is outside the declared subset",
                                     "converted as column"))
        if tag in CONTAINER_TAGS or tag in ROW_TAGS or tag in OUTSIDE_CONTAINER_TAGS:
            children: list[str] = []
            inline_flow = self.inline_flow_block(element, style, rules, variables)
            text = direct_text(element, preserve)
            has_blocks = has_block_children(element)
            # Controls, images and inline-level boxes in the content share one wrapping row with the text.
            # The container draws its own box around that row, as it does around any children.
            flow = self.has_flow_content(element, rules, variables) and display not in LAYOUT_DISPLAYS
            if ("avatar" in element.classes() or "team-avatar" in element.classes()) and text and not has_blocks and not flow:
                av_w = first_length(style, "width") or width
                av_h = first_length(style, "height") or height
                av_fill = background(style, self.unsupported, "style.css", element.line)
                if av_fill is None:
                    shades = re.findall(r"#[0-9a-fA-F]{6}", style.get("background", ""))
                    if shades:
                        channels = [tuple(int(shade[i:i + 2], 16) for i in (1, 3, 5)) for shade in shades]
                        mean = tuple(sum(channel[j] for channel in channels) // len(channels) for j in range(3))
                        av_fill = (mean[0] << 24) | (mean[1] << 16) | (mean[2] << 8) | 0xFF
                av_radius = first_length(style, "border-radius") or 0.0
                if "50%" in style.get("border-radius", "") and av_w and av_h:
                    av_radius = min(av_w, av_h) * 0.5
                if av_w and av_h:
                    av_args = [f'"{self.escape(text)}"', f'key = "{key}"', f"size = {size:.1f}",
                               f"width = {av_w:.1f}", f"height = {av_h:.1f}", "textAlign = 1",
                               "lineHeight = 1.0", f"paddingTop = {max((av_h - size) * 0.5, 0.0):.1f}"]
                    if ink is not None:
                        av_args.append(f"textColor = {self.color_literal(ink)}")
                    if av_fill is not None:
                        av_args.append(f"fillColor = {self.color_literal(av_fill)}")
                    if av_radius:
                        av_args.append(f"radius = {av_radius:.1f}")
                    for label, edge in zip(("marginTop", "marginRight", "marginBottom", "marginLeft"),
                                           margin_edges(style, available)):
                        if edge:
                            av_args.append(f"{label} = {edge:.1f}")
                    return avatar_status(element, key, av_w, av_h, av_radius,
                                         f"text({', '.join(av_args)})")
            inline_children = [child for child in element.children
                               if isinstance(child, Element) and child.tag in INLINE_TEXT]
            if text and not has_blocks and not inline_children and not inline_flow and not flow:
                text_args = [f'"{self.escape(text)}"', f'key = "{key}-text"', f"size = {size:.1f}"]
                if ink is not None:
                    text_args.append(f"textColor = {self.color_literal(ink)}")
                self.add_text_style(text_args, style, size)
                self.add_hover_text(text_args, element, rules, variables)
                self.add_active_text(text_args, element, rules, variables)
                ellipsis_width = None
                if width is not None or available is not None:
                    basis_width = width if width is not None else available
                    _, pad_right, _, pad_left = box_edges(style, "padding")
                    text_border = border(style, self.unsupported, "style.css", element.line)[0] or 0.0
                    border_left = border_side(style, "left") or text_border
                    border_right = border_side(style, "right") or text_border
                    if width is not None and uses_content_box(tag, style):
                        ellipsis_width = basis_width
                    else:
                        ellipsis_width = basis_width - pad_left - pad_right - border_left - border_right
                self.add_text_overflow(text_args, style, element, ellipsis_width)
                children.append(f"text({', '.join(text_args)})")
            inner_width = width if width is not None else available
            if display == "grid" and inner_width is not None:
                inner_width = max(0.0, inner_width - 2.0 * pad)
            inner_height = height if height is not None else available_height
            self.layout_heights[id(element)] = inner_height
            self.layout_widths[id(element)] = width if width is not None else available
            child_width = None
            grid_columns = grid_column_count(style, available) if display == "grid" else 0
            direction = flex_direction(style, "row" if display == "flex" or grid_columns > 1 or tag in ROW_TAGS else "column")
            builder = "row" if ((display == "flex" and direction in {"row", "row-reverse"}) or
                                (display == "grid" and grid_columns > 1) or tag in ROW_TAGS) else "column"
            overflow_y = style.get("overflow-y") or style.get("overflow")
            overflow_x = style.get("overflow-x") or style.get("overflow")
            scrolling_y = overflow_y in {"auto", "scroll"}
            scrolling_x = overflow_x in {"auto", "scroll"}
            scrolling = scrolling_y or scrolling_x
            content_box = uses_content_box(tag, style)
            pad_l, _, pad_r, _ = box_edges(style, "padding")
            total_border = border(style, self.unsupported, "style.css", element.line)[0] or 0.0
            border_l = border_side(style, "left") or total_border
            border_r = border_side(style, "right") or total_border
            if display == "grid" and inner_width is not None:
                child_width = (inner_width if content_box
                               else inner_width - pad_l - pad_r - border_l - border_r)
            elif builder == "column" and inner_width is not None:
                # An explicit content-box width is already the content width. An auto
                # width is the whole available box, so padding and borders come off it.
                child_width = (inner_width if content_box and width is not None
                               else inner_width - pad_l - pad_r - border_l - border_r)
            background_image = background_url(style)
            background_fixed = ("fixed" in style.get("background-attachment", "").lower().split()
                                or " fixed" in (" " + style.get("background", "").lower() + " "))
            if background_image and background_fixed:
                if not style.get("background-attachment"):
                    self.unsupported.append(
                        ("style.css", element.line, f"background: {style.get('background')}",
                         "background-attachment: fixed is outside the declared subset", "ignored"))
                background_image = None
            bg_width = bg_height = 0.0
            if background_image:
                source_asset = (self.source / background_image).resolve()
                if (source_asset.exists() and self.filter_chain and
                        source_asset.suffix.lower() != ".svg" and
                        not is_raster_asset(source_asset)):
                    detail = "non-SVG background"
                    self.unsupported.append(
                        ("index.html", element.line,
                         f"background-image: {background_image}",
                         f"{detail} under a CSS filter cannot be transformed exactly",
                         "skipped rather than painted unfiltered"))
                elif source_asset.exists():
                    asset_reference = background_image
                    if not self.filter_chain:
                        source_asset, asset_reference = self.engine_readable(
                            source_asset, asset_reference, element.line, f"background-image: {background_image}")
                    dest_rel = (Path("evidence/S2/generated") / self.source.name /
                                "assets" / self.filtered_asset_name(Path(asset_reference).name, key))
                    dest = ROOT / dest_rel
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    if (self.filter_chain and is_raster_asset(source_asset) and
                            source_asset.suffix.lower() != ".svg"):
                        dest = self.filtered_raster_copy(
                            source_asset, element.line,
                            f"background-image: {background_image}")
                    else:
                        self.write_background_asset(source_asset, dest, element.line)
                    bg_width = width if width is not None else available
                    bg_height = height
                    if bg_width and bg_height:
                        pad_top, pad_right, pad_bottom, pad_left = padding_edges(style, available)
                        border_top = border_side(style, "top") or total_border
                        border_bottom = border_side(style, "bottom") or total_border
                        if width is not None:
                            bg_width = (width + pad_left + pad_right if content_box
                                        else max(width - border_l - border_r, 0.0))
                        if height is not None:
                            bg_height = (height + pad_top + pad_bottom if content_box
                                         else max(height - border_top - border_bottom, 0.0))
                        left_origin = -pad_left
                        top_origin = -pad_top
                    if bg_width and bg_height:
                        position = background_position(style)
                        repeat_mode, repeat_text = background_repeat_mode(style)
                        repeat_code = REPEAT_CODE.get(repeat_mode)
                        if repeat_code is not None and repeat_code > 0:
                            tiling, issue = background_tiling(style, source_asset, bg_width, bg_height)
                            if tiling is not None:
                                children.insert(0, f'image(key = "{key}-bg", path = "{os.path.relpath(dest, ROOT)}", '
                                                   f'position = 1, left = {left_origin:.1f}, '
                                                   f'top = {top_origin:.1f}, '
                                                   f'width = {bg_width:.4f}, '
                                                   f'height = {bg_height:.4f}, fit = 2, shrink = 0.0, '
                                                   f'repeat = {repeat_code}, '
                                                   f'tileWidth = {tiling.tile_width:.4f}, '
                                                   f'tileHeight = {tiling.tile_height:.4f}, '
                                                   f'tileOffsetX = {tiling.offset_x:.4f}, '
                                                   f'tileOffsetY = {tiling.offset_y:.4f})')
                            else:
                                self.unsupported.append(
                                    ("index.html", element.line,
                                     f"background-repeat: {repeat_text}",
                                     issue or "background tiling cannot be resolved exactly",
                                     "single no-repeat tile"))
                                children.insert(0, f'image(key = "{key}-bg", path = "{os.path.relpath(dest, ROOT)}", '
                                                   f'position = 1, left = {left_origin:.1f}, '
                                                   f'top = {top_origin:.1f}, '
                                                   f'width = {bg_width:.4f}, '
                                                   f'height = {bg_height:.4f}, fit = 3, shrink = 0.0, '
                                                   f'objectPositionX = {position.x.fraction:.4f}, '
                                                   f'objectPositionY = {position.y.fraction:.4f})')
                        elif repeat_mode == "no-repeat":
                            explicit = background_explicit_size(style, bg_width, bg_height)
                            if explicit is not None:
                                image_w, image_h = explicit
                                if position.unsupported:
                                    self.unsupported.append(
                                        ("index.html", element.line,
                                         f"background-position: {position.text}",
                                         position.unsupported, "keyword/percentage fallback"))
                                children.insert(0, f'image(key = "{key}-bg", path = "{os.path.relpath(dest, ROOT)}", '
                                                   f'position = 1, '
                                                   f'left = {left_origin + background_axis_offset(position.x, image_w, bg_width):.1f}, '
                                                   f'top = {top_origin + background_axis_offset(position.y, image_h, bg_height):.1f}, '
                                                   f'width = {image_w:.1f}, height = {image_h:.1f}, '
                                                   f'fit = {0 if svg_preserves_aspect(source_asset) else 2}, '
                                                   f'shrink = 0.0)')
                            else:
                                if position.unsupported or position.x.absolute or position.y.absolute:
                                    reason = (position.unsupported or
                                              "absolute background offset needs an explicit background-size and no-repeat")
                                    self.unsupported.append(
                                        ("index.html", element.line,
                                         f"background-position: {position.text}",
                                         reason, "object-position"))
                                size_text = (style.get("background-size", "").strip().lower()
                                             or style.get("background", "").strip().lower())
                                intrinsic = not any(keyword in size_text
                                                    for keyword in ("cover", "contain", "100%"))
                                children.insert(0, f'image(key = "{key}-bg", path = "{os.path.relpath(dest, ROOT)}", '
                                                   f'position = 1, left = {left_origin:.1f}, '
                                                   f'top = {top_origin:.1f}, '
                                                   f'width = {bg_width:.1f}, height = {bg_height:.1f}, '
                                                   f'fit = {3 if intrinsic else background_fit(style)}, '
                                                   f'objectPositionX = {position.x.fraction:.4f}, '
                                                   f'objectPositionY = {position.y.fraction:.4f}, shrink = 0.0)')
                        elif repeat_mode in {"space", "round"}:
                            self.unsupported.append(
                                ("index.html", element.line,
                                 f"background-repeat: {repeat_text}",
                                 f"background-repeat: {repeat_mode} is outside the declared subset",
                                 "single tile"))
                            tiling, _ = background_tiling(style, source_asset, bg_width, bg_height)
                            if tiling is not None:
                                children.insert(0, f'image(key = "{key}-bg", path = "{os.path.relpath(dest, ROOT)}", '
                                                   f'position = 1, left = {left_origin + tiling.offset_x:.4f}, '
                                                   f'top = {top_origin + tiling.offset_y:.4f}, '
                                                   f'width = {tiling.tile_width:.4f}, height = {tiling.tile_height:.4f}, '
                                                   f'fit = 2, shrink = 0.0, '
                                                   f'objectPositionX = {position.x.fraction:.4f}, '
                                                   f'objectPositionY = {position.y.fraction:.4f})')
                            else:
                                children.insert(0, f'image(key = "{key}-bg", path = "{os.path.relpath(dest, ROOT)}", '
                                                   f'position = 1, left = {left_origin:.1f}, '
                                                   f'top = {top_origin:.1f}, '
                                                   f'width = {bg_width:.4f}, '
                                                   f'height = {bg_height:.4f}, fit = 3, shrink = 0.0, '
                                                   f'objectPositionX = {position.x.fraction:.4f}, '
                                                   f'objectPositionY = {position.y.fraction:.4f})')
                        else:
                            children.insert(0, f'image(key = "{key}-bg", path = "{os.path.relpath(dest, ROOT)}", '
                                               f'position = 1, left = {left_origin:.1f}, '
                                               f'top = {top_origin:.1f}, '
                                               f'width = {bg_width:.1f}, '
                                               f'height = {bg_height:.1f}, fit = {background_fit(style)}, '
                                               f'objectPositionX = {position.x.fraction:.4f}, '
                                               f'objectPositionY = {position.y.fraction:.4f}, shrink = 0.0)')
                else:
                    self.unsupported.append(("index.html", element.line, f"background-image: {background_image}",
                                             "missing asset", "skipped"))
                if children and children[0].startswith(f'image(key = "{key}-bg"'):
                    children[0] = (f'box(key = "{key}-bg-layer", position = 1, width = {bg_width:.1f}, '
                                   f'height = {bg_height:.1f}, children = [{children[0]}])')
            normal_children: list[str] = []
            entries: list[tuple[str, Style]] = []
            absolute_children: list[str] = []
            pre_cols, pre_rows = grid_tracks(style) if display == "grid" else ([], [])
            pre_columns = max(1, len(pre_cols))
            pre_fixed = 0.0
            pre_fr = 0
            for track in pre_cols:
                px, grow = track_size(track, inner_width)
                if px is not None: pre_fixed += px
                elif grow: pre_fr += 1
            auto_widths: dict[int, float] = {}
            grid_kids = [child for child in element.children
                         if isinstance(child, Element) and child.tag not in {"script", "style"}]
            grid_styles: dict[int, Style] = {}
            for kid in grid_kids:
                grid_styles[id(kid)] = declared_style(
                    kid, rules, variables, self.width, self.unsupported, "style.css")
            for kid_index, kid in enumerate(grid_kids):
                column = kid_index % pre_columns
                track = pre_cols[column] if column < len(pre_cols) else None
                if is_auto_track(track):
                    estimate = intrinsic_width(kid, grid_styles[id(kid)])
                    if estimate is not None:
                        auto_widths[column] = estimate
                        pre_fixed += estimate
            pre_gap_total = gap * max(0, pre_columns - 1)
            pre_distributed = ((inner_width - pre_fixed - pre_gap_total) / pre_fr) if inner_width is not None and pre_fr else None
            pre_row_fixed = 0.0
            pre_row_fr = 0
            for track in pre_rows:
                px, grow = track_size(track, inner_height)
                if px is not None: pre_row_fixed += px
                elif grow: pre_row_fr += 1
            pre_row_distributed = ((inner_height - pre_row_fixed) / pre_row_fr) if inner_height is not None and pre_row_fr else None

            # The grid content box is the outer element's height minus its own
            # padding and border.  Rows are distributed inside that box.
            grid_inner_height = inner_height
            if display == "grid" and grid_inner_height is not None and not content_box:
                grid_pad_top, _, grid_pad_bottom, _ = padding_edges(style, available)
                grid_border_top = border_side(style, "top") or total_border
                grid_border_bottom = border_side(style, "bottom") or total_border
                grid_inner_height = max(
                    0.0, grid_inner_height - grid_pad_top - grid_pad_bottom
                    - grid_border_top - grid_border_bottom)
            if display == "grid" and auto_track_count(style, inner_width):
                auto_count = auto_track_count(style, inner_width)
                grid_style = Style()
                grid_style.values = dict(style.values)
                grid_style.values["grid-template-columns"] = " ".join(["1fr"] * auto_count)
                track_cols, track_rows = grid_tracks(grid_style)
            else:
                track_cols, track_rows = (pre_cols, pre_rows) if display == "grid" else ([], [])
            columns_count = max(1, len(track_cols))
            row_count = len(track_rows)
            grid_cell_model = display == "grid" and (len(track_cols) > 1 or len(track_rows) > 1)
            fixed_total = 0.0
            fr_total_weight = 0.0
            for column_index, track in enumerate(track_cols):
                track_px, track_grow = track_size(track, inner_width)
                if track_px is not None:
                    fixed_total += track_px
                elif is_auto_track(track) and column_index in auto_widths:
                    fixed_total += auto_widths[column_index]
                elif track_grow:
                    weight = 1.0
                    if track.endswith("fr"):
                        try:
                            weight = float(track[:-2]) or 1.0
                        except ValueError:
                            weight = 1.0
                    fr_total_weight += weight
            grid_row_gap = gap_length(style, "column")
            gap_total = gap * max(0, columns_count - 1)
            distributed = ((inner_width - fixed_total - gap_total) / fr_total_weight) \
                if inner_width is not None and fr_total_weight > 0 else None
            fixed_row_total = 0.0
            fr_row_weight = 0.0
            for track in track_rows:
                track_px, track_grow = track_size(track, grid_inner_height)
                if track_px is not None:
                    fixed_row_total += track_px
                elif track_grow:
                    weight = 1.0
                    if track.endswith("fr"):
                        try:
                            weight = float(track[:-2]) or 1.0
                        except ValueError:
                            weight = 1.0
                    fr_row_weight += weight
            row_gap_total = grid_row_gap * max(0, row_count - 1)
            distributed_row = ((grid_inner_height - fixed_row_total - row_gap_total) / fr_row_weight) \
                if grid_inner_height is not None and fr_row_weight > 0 else None

            def grid_track_width(index: int) -> tuple[float | None, float]:
                track = track_cols[index] if index < len(track_cols) else None
                if track is None:
                    return None, 1.0
                track_px, track_grow = track_size(track, inner_width)
                if is_auto_track(track) and index in auto_widths:
                    return auto_widths[index], 0.0
                if track_grow:
                    if track.endswith("fr"):
                        try:
                            return None, float(track[:-2]) or 1.0
                        except ValueError:
                            return None, 1.0
                    return None, 1.0
                return track_px, 0.0

            def grid_span_width(start: int, span: int) -> tuple[float | None, float]:
                total = 0.0
                grow = 0.0
                unknown = False
                for index in range(start, start + span):
                    track_px, track_grow = grid_track_width(index)
                    if track_px is not None:
                        total += track_px
                    elif track_grow:
                        grow += track_grow
                    else:
                        unknown = True
                if grow:
                    if span > 1 and inner_width is not None:
                        fixed_total = 0.0
                        total_weight = 0.0
                        for index in range(columns_count):
                            track_px, track_grow = grid_track_width(index)
                            if track_px is not None:
                                fixed_total += track_px
                            elif track_grow:
                                total_weight += track_grow
                        unit = ((inner_width - fixed_total - gap * max(0, columns_count - 1)) /
                                total_weight) if total_weight > 0 else 0.0
                        if unit > 0:
                            grow += gap * (span - 1) / unit
                    return None, grow
                if unknown:
                    return None, float(max(1, span))
                return total + gap * max(0, span - 1), 0.0

            def grid_row_height(index: int) -> tuple[float | None, bool]:
                track = track_rows[index] if index < len(track_rows) else None
                if not track:
                    return None, False
                track_px, track_grow = track_size(track, grid_inner_height)
                if track_grow:
                    if distributed_row is not None and track.endswith("fr"):
                        try:
                            return distributed_row * (float(track[:-2]) or 1.0), False
                        except ValueError:
                            return distributed_row, False
                    return None, True
                return track_px, False

            def grid_row_span_height(start: int, span: int) -> float | None:
                total = 0.0
                for index in range(start, start + span):
                    track_px, track_grow = grid_row_height(index)
                    if track_px is None:
                        return None
                    total += track_px
                return total + grid_row_gap * max(0, span - 1)

            column_flow = False
            column_rows = 0
            column_positions: dict[int, tuple[int, int]] = {}
            if display == "grid" and grid_flow(style) == "column":
                column_flow = True
                if auto_track_count(style, inner_width):
                    self.unsupported.append((
                        "style.css", element.line,
                        f"grid-auto-flow: {style.get('grid-auto-flow')}",
                        "auto-fit columns are not supported in column flow",
                        "row flow"))
                    column_flow = False
                elif any(is_auto_track(track) for track in pre_cols):
                    self.unsupported.append((
                        "style.css", element.line,
                        f"grid-auto-flow: {style.get('grid-auto-flow')}",
                        "auto grid columns are not supported in column flow",
                        "row flow"))
                    column_flow = False
                else:
                    for kid in grid_kids:
                        kid_style = grid_styles[id(kid)]
                        for axis in ("column", "row"):
                            placement = explicit_grid_placement(kid_style, axis)
                            if placement:
                                origin = kid_style.origins.get(f"grid-{axis}", ("style.css", kid.line))
                                self.unsupported.append((
                                    origin[0], origin[1], f"grid-{axis}: {placement}",
                                    "explicit placement is not supported with grid-auto-flow: column",
                                    "row flow"))
                                column_flow = False
                    if column_flow:
                        column_rows = max(1, len(pre_rows))
                        flow_kids = [kid for kid in grid_kids
                                     if grid_styles[id(kid)].get("position") not in {"absolute", "fixed"}
                                     and grid_styles[id(kid)].get("display") != "none"]
                        needed_columns = ((len(flow_kids) + column_rows - 1) // column_rows
                                          if flow_kids else 0)
                        if needed_columns > pre_columns:
                            self.unsupported.append((
                                "style.css", element.line,
                                f"grid-auto-flow: {style.get('grid-auto-flow')}",
                                "column flow needs implicit columns beyond grid-template-columns",
                                "row flow"))
                            column_flow = False
                        else:
                            for index, kid in enumerate(flow_kids):
                                column_positions[id(kid)] = (index % column_rows, index // column_rows)
            flow_kids = [kid for kid in grid_kids
                         if grid_styles[id(kid)].get("position") not in {"absolute", "fixed"}
                         and grid_styles[id(kid)].get("display") != "none"]
            row_placements: dict[int, tuple[int, int, int, int]] = {}
            if display == "grid" and grid_cell_model:
                if column_flow:
                    for kid in flow_kids:
                        position = column_positions.get(id(kid))
                        if position is not None:
                            row_placements[id(kid)] = (position[0], position[1], 1, 1)
                else:
                    occupied: set[tuple[int, int]] = set()
                    pending: list[tuple[Element, Style, int | None, int, int | None, int, bool]] = []

                    def cells_free(row: int, column: int, row_span: int, column_span: int) -> bool:
                        if row < 0 or column < 0 or column + column_span > columns_count:
                            return False
                        if row_count > 0 and row_span > 1 and row + row_span > row_count:
                            return False
                        for row_index in range(row, row + row_span):
                            for column_index in range(column, column + column_span):
                                if (row_index, column_index) in occupied:
                                    return False
                        return True

                    def place_item(kid: Element, row: int, column: int,
                                   row_span: int, column_span: int) -> None:
                        for row_index in range(row, row + row_span):
                            for column_index in range(column, column + column_span):
                                occupied.add((row_index, column_index))
                        row_placements[id(kid)] = (row, column, row_span, column_span)

                    def report_placement_issue(kid: Element, kid_style: Style, reason: str) -> None:
                        value = kid_style.get("grid-row", "").strip()
                        axis = "row"
                        if not value or value.lower() == "auto":
                            value = kid_style.get("grid-column", "").strip()
                            axis = "column"
                        origin = kid_style.origins.get(f"grid-{axis}", ("style.css", kid.line))
                        self.unsupported.append((origin[0], origin[1], f"grid-{axis}: {value}",
                                                 reason, "auto placement"))

                    for kid in flow_kids:
                        kid_style = grid_styles[id(kid)]
                        column_value = kid_style.get("grid-column", "")
                        row_value = kid_style.get("grid-row", "")
                        column_start, column_span, column_full, column_issue = grid_integer_placement(
                            column_value, columns_count, "column")
                        row_start, row_span, _, row_issue = grid_integer_placement(
                            row_value, row_count, "row")
                        for axis, value, issue in (("column", column_value, column_issue),
                                                   ("row", row_value, row_issue)):
                            if issue:
                                origin = kid_style.origins.get(f"grid-{axis}", ("style.css", kid.line))
                                self.unsupported.append((
                                    origin[0], origin[1], f"grid-{axis}: {value}", issue,
                                    "auto placement"))
                        if column_issue:
                            column_start, column_span, column_full = None, 1, False
                        if row_issue:
                            row_start, row_span = None, 1
                        pending.append((kid, kid_style, column_start, column_span,
                                        row_start, row_span, column_full))

                    remaining: list[tuple[Element, Style, int | None, int, int | None, int, bool]] = []
                    for item in pending:
                        kid, kid_style, column_start, column_span, row_start, row_span, _full = item
                        if row_start is not None and column_start is not None:
                            if cells_free(row_start, column_start, row_span, column_span):
                                place_item(kid, row_start, column_start, row_span, column_span)
                                continue
                            report_placement_issue(
                                kid, kid_style, "overlapping grid placements are not supported")
                            remaining.append((kid, kid_style, None, column_span, None, row_span, False))
                        else:
                            remaining.append(item)

                    after_rows: list[tuple[Element, Style, int | None, int, int | None, int, bool]] = []
                    for item in remaining:
                        kid, kid_style, column_start, column_span, row_start, row_span, _full = item
                        if row_start is not None and column_start is None:
                            placed = False
                            for column_index in range(0, columns_count - column_span + 1):
                                if cells_free(row_start, column_index, row_span, column_span):
                                    place_item(kid, row_start, column_index, row_span, column_span)
                                    placed = True
                                    break
                            if not placed:
                                report_placement_issue(
                                    kid, kid_style,
                                    "row placement has no free columns in the declared grid")
                                after_rows.append((kid, kid_style, None, column_span, None, row_span, False))
                        else:
                            after_rows.append(item)

                    after_columns: list[tuple[Element, Style, int | None, int, int | None, int, bool]] = []
                    limit_rows = max(row_count, len(after_rows) + 2)
                    for item in after_rows:
                        kid, kid_style, column_start, column_span, row_start, row_span, _full = item
                        if column_start is not None and row_start is None:
                            placed = False
                            for row_index in range(0, limit_rows + row_span + 2):
                                if cells_free(row_index, column_start, row_span, column_span):
                                    place_item(kid, row_index, column_start, row_span, column_span)
                                    placed = True
                                    break
                            if not placed and row_span > 1:
                                report_placement_issue(
                                    kid, kid_style,
                                    "row span crosses implicit rows")
                                row_span = 1
                                for row_index in range(0, limit_rows + 2):
                                    if cells_free(row_index, column_start, 1, column_span):
                                        place_item(kid, row_index, column_start, 1, column_span)
                                        placed = True
                                        break
                            if not placed:
                                report_placement_issue(
                                    kid, kid_style,
                                    "column placement has no free rows in the declared grid")
                                after_columns.append((kid, kid_style, None, column_span, None, 1, False))
                        else:
                            after_columns.append(item)

                    cursor_row = 0
                    cursor_column = 0
                    for item in after_columns:
                        kid, kid_style, column_start, column_span, row_start, row_span, _full = item
                        if column_start is not None:
                            # A definite column without a row was already handled
                            # above; keep it out of the sequential cursor.
                            continue
                        position = None
                        scan_limit = cursor_row + max(1, len(after_columns)) + row_span + 2
                        row_index, column_index = cursor_row, cursor_column
                        while row_index < scan_limit:
                            if column_index + column_span > columns_count:
                                row_index += 1
                                column_index = 0
                                continue
                            if cells_free(row_index, column_index, row_span, column_span):
                                position = (row_index, column_index)
                                break
                            column_index += 1
                        if position is None and row_span > 1:
                            report_placement_issue(kid, kid_style, "row span crosses implicit rows")
                            row_span = 1
                            row_index, column_index = cursor_row, cursor_column
                            while row_index < scan_limit:
                                if column_index + column_span > columns_count:
                                    row_index += 1
                                    column_index = 0
                                    continue
                                if cells_free(row_index, column_index, 1, column_span):
                                    position = (row_index, column_index)
                                    break
                                column_index += 1
                        if position is None:
                            report_placement_issue(
                                kid, kid_style, "grid auto placement has no free cell")
                            position = (cursor_row, 0)
                        place_item(kid, position[0], position[1], row_span, column_span)
                        cursor_row, cursor_column = position[0], position[1] + column_span
                        if cursor_column >= columns_count:
                            cursor_row += 1
                            cursor_column = 0
            else:
                for kid in flow_kids:
                    kid_style = grid_styles[id(kid)]
                    for axis, count in (("row", row_count), ("column", columns_count)):
                        value = kid_style.get(f"grid-{axis}", "").strip()
                        if value and value.lower() != "auto":
                            _, _, _, issue = grid_integer_placement(value, count, axis)
                            if issue:
                                origin = kid_style.origins.get(f"grid-{axis}", ("style.css", kid.line))
                                self.unsupported.append((
                                    origin[0], origin[1], f"grid-{axis}: {value}", issue,
                                    "auto placement"))

            grid_col = 0
            grid_row = 0
            emitted_by_id: dict[int, str] = {}
            # Floats.  A block container stacks its in-flow children, and a float sits at the
            # flow position where it appears; `float_flow` tracks that position.
            block_flow = display not in {"flex", "inline-flex", "grid", "inline-grid"} and builder == "column"
            float_flow = FloatFlow()
            float_pad_top, float_pad_right, _, float_pad_left = padding_edges(style, available)
            float_pads = (float_pad_top, float_pad_right, float_pad_left)
            float_children: set[int] = set()
            wrap_pending: set[int] = set()
            # Inline content between block children is laid out in place, as anonymous blocks, which is what
            # a browser does. A grid keeps its own placement, so its children stay as they are.
            place_inline = (display not in {"grid", "inline-grid"}
                            and any(isinstance(child, Element) for child in element.children))
            flow_children = ([] if inline_flow or flow else
                             self.group_inline_children(element, rules, variables, block_flow)
                             if place_inline else element.children)
            anonymous_style = Style()
            inline_runs = 0
            for child in flow_children:
                if isinstance(child, InlineRun):
                    nodes = self.inline_lines(element, child.items, rules, variables, depth, child_width,
                                              style, size, ink, f"{key}-inline{inline_runs}", preserve)
                    inline_runs += 1
                    if nodes and block_flow and float_flow.floats:
                        self.unsupported.append((
                            "index.html", element.line, f"<{element.tag}>",
                            "text beside a float in a block with other children is not wrapped around it",
                            "not wrapped"))
                    for node in nodes:
                        entries.append((node, anonymous_style))
                    if nodes and block_flow:
                        # An anonymous block has no declared height, so a float after it has no known place.
                        float_flow.known = False
                    continue
                if isinstance(child, Element) and child.tag not in {"script", "style"}:
                    child_style = grid_styles.get(id(child))
                    if child_style is None:
                        child_style = declared_style(child, rules, variables, self.width, self.unsupported, "style.css")
                    emit_width = child_width
                    emit_height = None
                    placement = row_placements.get(id(child)) if display == "grid" else None
                    if placement is not None:
                        grid_row, grid_col, row_span, column_span = placement
                        span_width, span_grow = grid_span_width(grid_col, column_span)
                        if span_width is not None:
                            emit_width = span_width
                        elif span_grow and distributed is not None:
                            emit_width = distributed * span_grow
                        else:
                            emit_width = inner_width
                        if row_span > 1:
                            emit_height = grid_row_span_height(grid_row, row_span)
                        else:
                            track_px, track_grow = grid_row_height(grid_row)
                            if track_px is not None:
                                emit_height = track_px
                            elif track_grow and distributed_row is not None:
                                emit_height = distributed_row
                    elif display == "grid" and not grid_cell_model:
                        if column_flow:
                            grid_row, grid_col = column_positions.get(id(child), (0, 0))
                        placement_value = child_style.get("grid-column", "")
                        full = "span" in placement_value or (
                            placement_value.strip().startswith("1") and "-1" in placement_value)
                        if full:
                            emit_width = inner_width
                        elif pre_cols:
                            track = pre_cols[grid_col] if grid_col < len(pre_cols) else None
                            px, grow = track_size(track, inner_width) if track else (None, True)
                            if is_auto_track(track) and grid_col in auto_widths:
                                emit_width = auto_widths[grid_col]
                            else:
                                emit_width = px if px is not None else (pre_distributed if grow else inner_width)
                        else:
                            emit_width = inner_width
                        if pre_rows:
                            rt = pre_rows[grid_row] if grid_row < len(pre_rows) else None
                            px, grow = track_size(rt, inner_height) if rt else (None, False)
                            if px is not None:
                                emit_height = px
                            elif grow:
                                emit_height = pre_row_distributed
                    if child_style.get("align-self", "").strip() in {"center", "flex-start", "flex-end", "start", "end"}:
                        emit_height = None
                    if (emit_width is not None and child_style.get("width", "").strip() in {"", "auto"}
                            and not (display == "grid" and grid_cell_model and placement is not None
                                     and (child_style.get("justify-self", "").strip() or
                                          style.get("justify-items", "").strip()) in {"start", "center", "end",
                                                                                       "flex-start", "flex-end"})):
                        emit_width = grid_child_width(child_style, emit_width)
                    if display == "grid":
                        self.stretch_sizes[id(child)] = grid_stretch_sizes(
                            child_style, style, emit_width, emit_height)
                    out_of_flow = child_style.get("position", "").strip() in {"absolute", "fixed"}
                    float_side = child_style.get("float", "").strip().lower()
                    if float_side in {"left", "right"} and not out_of_flow and not block_flow:
                        float_origin = child_style.origins.get("float", ("style.css", child.line))
                        self.unsupported.append((float_origin[0], float_origin[1], f"float: {float_side}",
                                                 "a float inside a flex or grid container is laid out as an item",
                                                 "ignored"))
                    is_float = float_side in {"left", "right"} and block_flow and not out_of_flow
                    border_top = 0.0
                    float_mark = len(float_flow.floats)
                    if is_float:
                        self.place_float(float_flow, child, child_style, float_side, inner_width,
                                         available_height, float_pads)
                        float_children.add(id(child))
                    elif block_flow and not out_of_flow:
                        clear = child_style.get("clear", "").strip().lower()
                        cleared = {"left", "right"} if clear == "both" else {clear} & {"left", "right"}
                        override = self.margin_overrides.get(id(child))
                        top_margin = override[0] if override is not None else margin_edges(child_style, inner_width)[0]
                        border_top = float_flow.edge + float_flow.margin + top_margin
                        if cleared and float_flow.known:
                            border_top = max(border_top, max(
                                (bottom for side, _, _, bottom in float_flow.floats if side in cleared), default=0.0))
                        is_text = child.tag in {"p", "h1", "h2", "h3", "h4", "h5", "h6", "pre"} or (
                            not any(isinstance(node, Element) for node in child.children)
                            and bool(direct_text(child, False).strip())) or self.inline_flow_block(
                            child, child_style, rules, variables)
                        if is_text:
                            wrap = self.text_wrap_for(float_flow, border_top)
                            if wrap is not None:
                                self.text_wraps[id(child)] = wrap
                                wrap_pending.add(id(child))
                            elif float_flow.floats and not float_flow.known:
                                self.unsupported.append((
                                    "index.html", child.line, f"<{child.tag}>",
                                    "text after content with no declared height is not wrapped around a float",
                                    "not wrapped"))
                    emitted = self.emit(child, rules, variables, depth + 1, emit_width, emit_height)
                    if not emitted:
                        if is_float:
                            # A hidden float takes no space and wraps no text.
                            del float_flow.floats[float_mark:]
                            float_children.discard(id(child))
                        continue
                    emitted_by_id[id(child)] = emitted
                    if id(child) in wrap_pending and id(child) not in self.text_wrap_used:
                        self.unsupported.append((
                            "index.html", child.line, f"<{child.tag}>",
                            "text wraps around a float only when the element is one text run", "not wrapped"))
                    if block_flow and not is_float and not out_of_flow:
                        child_height = parse_length(child_style.get("height", "").strip(), available_height)
                        if child_height is None:
                            float_flow.known = False
                        elif float_flow.known:
                            float_flow.edge = border_top + child_height
                            float_flow.margin = margin_edges(child_style, inner_width)[2]
                    if display == "grid" and not grid_cell_model:
                        if column_flow:
                            grid_row, grid_col = column_positions.get(id(child), (0, 0))
                        placement_value = child_style.get("grid-column", "")
                        full = "span" in placement_value or (
                            placement_value.strip().startswith("1") and "-1" in placement_value)
                        if full:
                            grid_row += 1
                            grid_col = 0
                        else:
                            grid_col += 1
                            if grid_col >= pre_columns:
                                grid_col = 0
                                grid_row += 1
                    if child_style.get("position") == "absolute" or id(child) in float_children:
                        absolute_children.append(emitted)
                    else:
                        entries.append((emitted, child_style))
            if flow:
                # The content is one row, in document order, so each text run and each atom keeps its place.
                children.append(self.emit_inline_flow(element, rules, variables, depth, available, style, size,
                                                      ink, f"{key}-flow", preserve, []))
            if inline_flow:
                # The whole content is one paragraph, so its text and inline children share one node.
                children.append(self.text_block_node(
                    element, f"{key}-text", style, size, ink, preserve, rules, variables,
                    width=None, available=available, item_shrink=0.0, min_height=0.0,
                    margins=(0.0, 0.0, 0.0, 0.0), box=True))
            own = "" if inline_flow or flow or place_inline else own_text(element, preserve)
            if own and any(isinstance(child, Element) for child in element.children) and style.get("position") not in {"absolute", "fixed"}:
                own_args = [f'"{self.escape(own)}"', f'key = "{key}-own-text"', f"size = {size:.1f}"]
                if ink is not None:
                    own_args.append(f"textColor = {self.color_literal(ink)}")
                self.add_text_style(own_args, style, size)
                children.append(f"text({', '.join(own_args)})")

            if display == "grid" and grid_cell_model:
                rows_used = max((placement[0] + placement[2]
                                 for placement in row_placements.values()), default=0)
                rows_total = max(row_count, rows_used, 1)
                slots: list[list[tuple[str, Style, int, int] | None]] = [
                    [None] * columns_count for _ in range(rows_total)]
                covered: set[tuple[int, int]] = set()
                for kid in grid_kids:
                    placement = row_placements.get(id(kid))
                    if placement is None:
                        continue
                    row_index, column_index, row_span, column_span = placement
                    if row_index >= rows_total or column_index >= columns_count:
                        continue
                    slots[row_index][column_index] = (
                        emitted_by_id.get(id(kid), ""), grid_styles[id(kid)],
                        row_span, column_span)
                    for covered_row in range(row_index, min(row_index + row_span, rows_total)):
                        for covered_column in range(column_index, min(column_index + column_span,
                                                                     columns_count)):
                            if (covered_row, covered_column) != (row_index, column_index):
                                covered.add((covered_row, covered_column))
                row_justify = 0
                justify_content = style.get("justify-content", "").strip()
                if justify_content and justify_content != "normal":
                    if justify_content == "stretch":
                        if any(is_auto_track(track) for track in track_cols):
                            self.unsupported.append((
                                "style.css", element.line, "justify-content: stretch",
                                "stretching auto grid columns is not supported", "start"))
                        row_justify = 1
                    else:
                        row_justify = GRID_CONTAINER_ALIGN.get(justify_content, 0)
                        if not row_justify:
                            self.unsupported.append((
                                "style.css", element.line, f"justify-content: {justify_content}",
                                "alignment value is outside the supported subset", "start"))
                grid_rows: list[str] = []
                for row_index in range(rows_total):
                    row_width, row_grow = grid_row_height(row_index)
                    cells: list[str] = []
                    for column_index in range(columns_count):
                        if (row_index, column_index) in covered:
                            continue
                        slot = slots[row_index][column_index]
                        if slot is None:
                            cell_width, cell_grow = grid_span_width(column_index, 1)
                            if cell_width is not None:
                                cells.append(
                                    f'row(key = "{key}-cell-{row_index}-{column_index}", '
                                    f'width = {cell_width:.1f}, minWidth = 0.0, minHeight = -2.0, '
                                    f'shrink = 0, children = [])')
                            else:
                                cells.append(
                                    f'row(key = "{key}-cell-{row_index}-{column_index}", '
                                    f'grow = {cell_grow:.1f}, {"flexBasis = 0.0, " if cell_grow > 0 else ""}shrink = 0, minWidth = 0.0, '
                                    f'minHeight = -2.0, children = [])')
                            continue
                        emitted, child_style, row_span, column_span = slot
                        alignment = (child_style.get("justify-self", "").strip() or
                                     style.get("justify-items", "").strip())
                        justify_code = GRID_ITEM_ALIGN.get(alignment, 0)
                        cell_justify = (f", justify = {justify_code}"
                                        if justify_code in {1, 2, 3} else "")
                        centered = child_style.get("align-self", "").strip() in {
                            "center", "flex-start", "flex-end", "start", "end"}
                        if row_span > 1:
                            vertical_alignment = (child_style.get("align-self", "").strip() or
                                                  style.get("align-items", "").strip())
                            if vertical_alignment in {"center", "flex-end", "end"}:
                                origin = child_style.origins.get(
                                    "grid-row", ("style.css", element.line))
                                self.unsupported.append((
                                    origin[0], origin[1],
                                    f"grid-row: {child_style.get('grid-row')}",
                                    "row span with non-stretch vertical alignment is not supported",
                                    "stretch"))
                        cell_width, cell_grow = grid_span_width(column_index, column_span)
                        forced_width = None
                        if (child_style.get("width", "").strip() in {"", "auto"}
                                and justify_code not in {1, 2, 3} and cell_width is not None):
                            forced_width = grid_child_width(child_style, cell_width)
                        forced_height = None
                        if not centered and child_style.get("height", "").strip() in {"", "auto"}:
                            if row_span > 1:
                                forced_height = grid_row_span_height(row_index, row_span)
                                if forced_height is None:
                                    origin = child_style.origins.get(
                                        "grid-row", ("style.css", element.line))
                                    self.unsupported.append((
                                        origin[0], origin[1],
                                        f"grid-row: {child_style.get('grid-row')}",
                                        "row span crosses auto-sized tracks", "content height"))
                            else:
                                forced_height = row_width
                        child_expr = force_dimensions(emitted, forced_width, forced_height)
                        # The cell is what the grid row aligns, so an item's own align-self
                        # must position the cell as well as the item inside it.
                        cell_self = {"start": 1, "flex-start": 1, "center": 2,
                                     "end": 3, "flex-end": 3}.get(
                                         child_style.get("align-self", "").strip(), 0)
                        cell_self_arg = f", alignSelf = {cell_self}" if cell_self else ""
                        if cell_width is not None:
                            cells.append(
                                f'row(key = "{key}-cell-{row_index}-{column_index}", '
                                f'width = {cell_width:.1f}, minWidth = 0.0, minHeight = -2.0, '
                                f'shrink = 0, align = 4{cell_justify}{cell_self_arg}, children = [{child_expr}])')
                        else:
                            cells.append(
                                f'row(key = "{key}-cell-{row_index}-{column_index}", '
                                f'grow = {cell_grow:.1f}, {"flexBasis = 0.0, " if cell_grow > 0 else ""}shrink = 0, minWidth = 0.0, '
                                f'minHeight = -2.0, align = 4{cell_justify}{cell_self_arg}, children = [{child_expr}])')
                    grid_align = {"flex-start": 1, "start": 1, "center": 2, "flex-end": 3,
                                  "end": 3, "stretch": 4}.get(
                                      style.get("align-items", "").strip(), 4)
                    row_args = [f'key = "{key}-grid-row-{row_index}"', f'gap = {gap:.1f}',
                                f'align = {grid_align}', 'minHeight = -2.0']
                    if row_width is not None:
                        row_args.append(f"height = {row_width:.1f}")
                    elif row_grow:
                        row_args.append("grow = 1.0")
                        row_args.append("flexBasis = 0.0")
                    if row_justify:
                        row_args.append(f"justify = {row_justify}")
                    row_args.append(f'children = [{", ".join(cells)}]')
                    grid_rows.append(f'row({", ".join(row_args)})')
                align_content = style.get("align-content", "").strip()
                align_content_code = 0
                if align_content and align_content != "normal":
                    if align_content == "stretch":
                        if any(is_auto_track(track) for track in track_rows):
                            self.unsupported.append((
                                "style.css", element.line, "align-content: stretch",
                                "stretching auto grid rows is not supported", "start"))
                        align_content_code = 1
                    else:
                        align_content_code = GRID_CONTAINER_ALIGN.get(align_content, 0)
                        if not align_content_code:
                            self.unsupported.append((
                                "style.css", element.line, f"align-content: {align_content}",
                                "alignment value is outside the supported subset", "start"))
                grid_height = (f', height = {grid_inner_height:.1f}'
                               if grid_inner_height is not None else '')
                align_content_arg = (f', justify = {align_content_code}'
                                     if align_content_code else '')
                normal_children = [
                    f'column(key = "{key}-grid", gap = {grid_row_gap:.1f}, grow = 1.0, '
                    f'shrink = 0, alignSelf = 4, minHeight = -2.0{grid_height}'
                    f'{align_content_arg}, children = [{", ".join(grid_rows)}])']
            else:
                normal_children = []
                row_flex_container = (display in {"flex", "inline-flex"} and builder == "row")
                column_flex_container = (display in {"flex", "inline-flex"} and builder == "column")
                for spacer_index, (emitted_child, child_style) in enumerate(entries):
                    margin_tokens = child_style.get("margin", "").split()
                    auto_left = row_flex_container and child_style.get("margin-left", "").strip() == "auto"
                    auto_right = row_flex_container and child_style.get("margin-right", "").strip() == "auto"
                    if row_flex_container:
                        if len(margin_tokens) == 1:
                            auto_left = auto_right = margin_tokens[0] == "auto"
                        elif len(margin_tokens) == 2:
                            auto_left = auto_right = margin_tokens[1] == "auto"
                        elif len(margin_tokens) == 3:
                            auto_right, auto_left = margin_tokens[1] == "auto", margin_tokens[2] == "auto"
                        elif len(margin_tokens) >= 4:
                            auto_right, auto_left = margin_tokens[1] == "auto", margin_tokens[3] == "auto"
                    auto_top = auto_bottom = False
                    if column_flex_container:
                        vertical_tokens = child_style.get("margin", "").split()
                        if len(vertical_tokens) in (1, 2):
                            auto_top = auto_bottom = vertical_tokens[0] == "auto"
                        elif len(vertical_tokens) >= 3:
                            auto_top, auto_bottom = vertical_tokens[0] == "auto", vertical_tokens[2] == "auto"
                        auto_top = auto_top or child_style.get("margin-top", "").strip() == "auto"
                        auto_bottom = auto_bottom or child_style.get("margin-bottom", "").strip() == "auto"
                    if auto_top:
                        normal_children.append(f'box(key = "{key}-auto-spacer-{spacer_index}", grow = 1.0)')
                    if auto_left:
                        normal_children.append(f'box(key = "{key}-auto-spacer-{spacer_index}", grow = 1.0)')
                    normal_children.append(emitted_child)
                    if auto_right:
                        normal_children.append(f'box(key = "{key}-auto-spacer-{spacer_index}-r", grow = 1.0)')
                    if auto_bottom:
                        normal_children.append(f'box(key = "{key}-auto-spacer-{spacer_index}-b", grow = 1.0)')
            children.extend(normal_children)
            children.extend(absolute_children)
            if display == "grid" and len(normal_children) == 1 and grid_columns > 1:
                builder = "column"
            if tag == "table":
                direction = "column"
            if scrolling:
                scroll_args = [f"shrink = {kes_double(item_shrink)}"]
                if explicit_min_zero:
                    set_named_arg(scroll_args, "minHeight", "-2.0")
                elif min_height:
                    set_named_arg(scroll_args, "minHeight", f"{kes_double(min_height)}")
                if width is not None:
                    scroll_args.append(f"width = {width:.1f}")
                grow = flex_components(style)[0]
                if grow or "flex-grow" in style.values or "flex" in style.values:
                    scroll_args.append(f"grow = {grow:.1f}")
                scroll_height = height
                if scroll_height is not None:
                    scroll_args.append(f"height = {scroll_height:.1f}")
                if pad:
                    scroll_args.append(f"padding = {pad:.1f}")
                if gap:
                    scroll_args.append(f"gap = {gap:.1f}")
                if fill is not None:
                    scroll_args.append(f"fillColor = {self.color_literal(fill)}")
                if radius:
                    scroll_args.append(f"radius = {radius:.1f}")
                scroll_args.append(f'key = "{key}"')
                scroll_args.append(f'scrollY = offsets.y("{key}")')
                scroll_args.append(f'scrollX = offsets.x("{key}")')
                self.scroll_keys.append(key)
                if children:
                    inner = "\n".join(" " * (depth + 2) + child + "," for child in children)
                    scroll_args.append("children = [\n" + inner + "\n" + " " * depth + "]")
                else:
                    scroll_args.append("children = []")
                return f"scroll({', '.join(scroll_args)})"
            args = common()
            if display == "grid" and not grid_cell_model:
                align_content = style.get("align-content", "").strip()
                if align_content and align_content != "normal":
                    if align_content == "stretch":
                        if not track_rows or any(is_auto_track(track) for track in track_rows):
                            self.unsupported.append((
                                "style.css", element.line, "align-content: stretch",
                                "stretching auto grid rows is not supported", "start"))
                        justify = 1
                    else:
                        justify = GRID_CONTAINER_ALIGN.get(align_content, 0)
                        if not justify:
                            self.unsupported.append((
                                "style.css", element.line, f"align-content: {align_content}",
                                "alignment value is outside the supported subset", "start"))
            if align:
                args.append(f"align = {align}")
            if justify:
                args.append(f"justify = {justify}")
            if children:
                inner = "\n".join(" " * (depth + 2) + child + "," for child in children)
                args.append("children = [\n" + inner + "\n" + " " * depth + "]")
            else:
                args.append("children = []")
            args.append(f'key = "{key}"')
            if self.live and builder in {"row", "column", "box"} and not any(
                    item[1] == key for item in self.live_messages):
                self.live_next_message += 1
                message = self.live_next_message
                self.live_messages.append((message, key))
                args.append(f"msg = {message}")
            if builder == "box":
                corners = corner_radii(style, width, height)
                if corners is not None:
                    args.extend([f"radiusTL = {corners[0]:.1f}", f"radiusTR = {corners[1]:.1f}",
                                 f"radiusBL = {corners[3]:.1f}", f"radiusBR = {corners[2]:.1f}"])
            return f"{builder}({', '.join(args)})"

        self.unsupported.append(("index.html", element.line, f"<{tag}>", "tag is outside the declared subset", "converted as column"))
        children = []
        for child in element.children:
            if isinstance(child, Element):
                emitted = self.emit(child, rules, variables, depth + 1, width,
                                    height if height is not None else available_height)
                if emitted:
                    children.append(emitted)
        args = common()
        if children:
            inner = "\n".join(" " * (depth + 2) + child + "," for child in children)
            args.append("children = [\n" + inner + "\n" + " " * depth + "]")
        else:
            args.append("children = []")
        args.append(f'key = "{key}"')
        return f"column({', '.join(args)})"

    @staticmethod
    def escape(value: str) -> str:
        return value.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\r", "\\r").replace("\t", "\\t")

    def live_dom(self, body: Element, rules: list[Rule], css_vars: dict[str, str]) -> tuple[list[str], dict[str, str]]:
        lines: list[str] = []
        variables: dict[str, str] = {}
        for rule in rules:
            if rule.media_max is not None:
                continue
            for selector in [part.strip() for part in rule.selector.split(",") if part.strip()]:
                if "::" in selector or ":nth-" in selector and ":nth-child" not in selector and ":nth-of-type" not in selector or ":first-" in selector and ":first-child" not in selector or ":last-" in selector and ":last-child" not in selector:
                    continue
                for name, value, _line in rule.declarations:
                    if "var(" in value or "calc(" in value or "!important" in value:
                        continue
                    if name == "cursor" and "url(" in value:
                        asset = cursor_asset(self.source, self.out, value)
                        if asset is not None:
                            value = CURSOR_URL.sub(f'url("{asset[0]}")', value, count=1)
                    lines.append(
                        f'domAddRule(dom, "{self.escape(selector)}", '
                        f'"{self.escape(name)}", "{self.escape(value)}")'
                    )
        index = [0]
        text_index = [0]

        def walk(element: Element, parent: str | None) -> str:
            variable = f"d{index[0]}"
            index[0] += 1
            key = self.key(element)
            variables[key] = variable
            self.live_styles[key] = declared_style(element, rules, css_vars,
                                                   self.width, self.unsupported, "style.css")
            lines.append(f'let {variable} := domElement(dom, "{self.escape(element.tag)}")')
            lines.append(f'domSetAttribute(dom, {variable}, "data-kui-key", "{self.escape(key)}")')
            for name, value in element.attrs.items():
                if name == "style" or name.startswith("on"):
                    continue
                lines.append(
                    f'domSetAttribute(dom, {variable}, "{self.escape(name)}", '
                    f'"{self.escape(value)}")'
                )
            if parent is not None:
                lines.append(f"domAppend(dom, {parent}, {variable})")
            if element.tag in {"input", "textarea"}:
                self.live_inputs.append((key, variable))
                value = element.attr("value")
                if value:
                    text_var = f"t{text_index[0]}"
                    text_index[0] += 1
                    lines.append(f'let {text_var} := domText(dom, "{self.escape(value)}")')
                    lines.append(f"domAppend(dom, {variable}, {text_var})")
            child_entries = []
            display = declared_style(element, rules, css_vars, self.width, self.unsupported,
                                     "style.css").get("display")
            for child_index, child in enumerate(element.children):
                order = 0
                if isinstance(child, Element) and display in {"flex", "grid"}:
                    raw = declared_style(child, rules, css_vars, self.width, self.unsupported,
                                         "style.css").get("order", "").strip()
                    if re.fullmatch(r"-?[0-9]+", raw):
                        order = int(raw)
                child_entries.append((order, child_index, child))
            if any(entry[0] != 0 for entry in child_entries):
                child_entries.sort(key=lambda entry: (entry[0], entry[1]))
            for _order, _child_index, child in child_entries:
                if isinstance(child, Element):
                    if child.tag not in {"script", "style"}:
                        walk(child, variable)
                elif child.strip():
                    text_var = f"t{text_index[0]}"
                    text_index[0] += 1
                    lines.append(f'let {text_var} := domText(dom, "{self.escape(child.strip())}")')
                    lines.append(f"domAppend(dom, {variable}, {text_var})")
            return variable

        walk(body, None)
        return lines, variables

    def live_script(self) -> str:
        parts: list[str] = []
        html = (self.source / "index.html").read_text(encoding="utf-8")
        for match in re.finditer(r"<script([^>]*)>(.*?)</script>", html, re.S | re.I):
            attrs, body = match.group(1), match.group(2)
            src_match = re.search(r"\bsrc\s*=\s*[\"']([^\"']+)[\"']", attrs, re.I)
            if src_match:
                src = src_match.group(1)
                if "://" in src:
                    self.unsupported.append(("index.html", 0, f'src="{src}"',
                                             "remote script is not loaded by the live bridge", "reported"))
                    continue
                path = (self.source / src).resolve()
                if path.is_file():
                    parts.append(path.read_text(encoding="utf-8"))
                else:
                    self.unsupported.append(("index.html", 0, f'src="{src}"',
                                             "script source is missing", "reported"))
            elif body.strip():
                parts.append(body)
        if not parts:
            script_path = self.source / "app.js"
            if script_path.exists():
                parts.append(script_path.read_text(encoding="utf-8"))
        if getattr(self, "body", None) is not None:
            for element in self.walk(self.body):
                handler = element.attr("onclick")
                if handler:
                    key = self.key(element)
                    parts.append(
                        f"document.querySelector('[data-kui-key=\"{key}\"]')"
                        f".addEventListener('click', function(event) {{ {handler} }});"
                    )
        return "\n".join(parts)

    def transition_for(self, style: Style, property_name: str) -> tuple[float, int]:
        easing_names = {"linear": 0, "ease": 4, "ease-out": 6, "ease-in": 5, "ease-in-out": 7}
        shorthand = style.get("transition", "")
        if shorthand:
            for part in shorthand.split(","):
                tokens = part.strip().split()
                if not tokens:
                    continue
                name = None
                duration = 0.0
                easing = 1
                for token in tokens:
                    if token in easing_names:
                        easing = easing_names[token]
                    elif token.endswith("ms"):
                        try: duration = float(token[:-2])
                        except ValueError: pass
                    elif token.endswith("s"):
                        try: duration = float(token[:-1]) * 1000.0
                        except ValueError: pass
                    else:
                        name = token
                if name in {None, "all", property_name} and duration > 0:
                    return duration, easing
        properties = [item.strip() for item in style.get("transition-property", "").split(",") if item.strip()]
        durations = [item.strip() for item in style.get("transition-duration", "").split(",") if item.strip()]
        mixed = [item.strip() for item in style.get("transition-timing-function", "").split(",") if item.strip()]
        for index, name in enumerate(properties):
            if name not in {property_name, "all"} or index >= len(durations):
                continue
            raw = durations[index]
            try:
                duration = float(raw[:-2]) if raw.endswith("ms") else float(raw[:-1]) * 1000.0
            except ValueError:
                continue
            easing = easing_names.get(mixed[index] if index < len(mixed) else "ease", 4)
            if duration > 0:
                return duration, easing
        return 0.0, 1

    def animation_gap(self, key: str, prop: str, construct: str, reason: str, fallback: str) -> None:
        style = self.live_styles.get(key)
        file, line = style.origins.get(prop, ("style.css", self.element_lines.get(key, 1))) if style else (
            "style.css", self.element_lines.get(key, 1))
        self.unsupported.append((file, line, construct, reason, fallback))

    @staticmethod
    def keyframe_value(name: str, raw: str) -> float | None:
        value = raw.strip().lower()
        if name == "opacity":
            if PLAIN_NUMBER.match(value) is None:
                return None
            number = float(value)
            return number if 0.0 <= number <= 1.0 else None
        if KEYFRAME_LENGTH.match(value) is None:
            return None
        return float(value[:-2]) if value.endswith("px") else float(value)

    def animation_plan(self, key: str) -> list[tuple[int, list[float], float, list[float]]]:
        """One plan per animated property: (property id, stop values, duration ms, timing array).
        A later animation on the same property replaces an earlier one, as it does in CSS."""
        style = self.live_styles.get(key)
        if style is None or (not any(prop in style.values for prop in ANIMATION_PROPERTIES)
                             and "transform" not in style.values):
            return []
        if style.get("display") == "none":
            self.animation_gap(key, "animation", "animation", "animated element is display:none",
                               "animation skipped")
            return []
        animations, gaps = parse_animations(style)
        for prop, value, reason, fallback in gaps:
            self.animation_gap(key, prop, f"{prop}: {value}", reason, fallback)
        chosen: dict[int, tuple[int, list[float], float, list[float]]] = {}
        for animation in animations:
            for plan in self.animation_tracks(key, style, animation):
                chosen[plan[0]] = plan
        return list(chosen.values())

    def complete_keyframes(self, key: str, style: Style, block: Keyframes,
                           present: set[str]) -> list[KeyframeStop] | None:
        """Keyframes without a 0% or 100% stop take the element's own value there, as CSS does."""
        stops = list(block.stops)
        names = sorted(present - {"animation-timing-function"})
        for offset in (0.0, 100.0):
            edge = stops[0] if offset == 0.0 else stops[-1]
            if edge.offset == offset:
                continue
            declarations: list[tuple[str, str, int]] = []
            for name in names:
                value = style.get(name)
                if not value:
                    self.animation_gap(key, "animation-name", f"@keyframes {block.name}",
                                       f"no computed {name} for the implied keyframe", "animation skipped")
                    return None
                declarations.append((name, value, block.line))
            if offset == 0.0:
                stops.insert(0, KeyframeStop(offset, declarations))
            else:
                stops.append(KeyframeStop(offset, declarations))
        if len(stops) > 8:
            self.animation_gap(key, "animation-name", f"@keyframes {block.name}",
                               "more than eight keyframes are not supported", "animation skipped")
            return None
        return stops

    def animation_tracks(self, key: str, style: Style,
                         animation: Animation) -> list[tuple[int, list[float], float, list[float]]]:
        """The keyframe plans for one animation: (property id, stop values, duration ms, timing array)."""
        block = self.keyframes.get(animation.name)
        if block is None:
            self.animation_gap(key, "animation-name", f"animation-name: {animation.name}",
                               f"no @keyframes rule named {animation.name}", "no animation")
            return []
        if block.error:
            self.animation_gap(key, "animation-name", f"@keyframes {block.name}", block.error,
                               "animation skipped")
            return []
        present = {name for stop in block.stops for name, _value, _line in stop.declarations}
        stops = self.complete_keyframes(key, style, block, present)
        if stops is None:
            return []
        segments: list[Timing] = []
        for index in range(len(stops) - 1):
            declared = [value for name, value, _line in stops[index].declarations
                        if name == "animation-timing-function"]
            if not declared:
                segments.append(animation.timing)
                continue
            timing, reason = parse_timing(declared[-1])
            if timing is None:
                self.animation_gap(key, "animation-timing-function",
                                   f"animation-timing-function: {declared[-1]}", reason, "ease")
                timing = Timing(easing=4)
            segments.append(timing)
        timing_values = timing_array(animation, [stop.offset / 100.0 for stop in stops], segments)
        reported: set[str] = set()
        for stop in stops:
            for name, value, decl_line in stop.declarations:
                if name in {"opacity", "width", "height", "border-radius", "transform",
                            "animation-timing-function",
                            *(color_name for color_name, _ in COLOR_ANIMATED_PROPERTIES)} or name in reported:
                    continue
                reported.add(name)
                self.unsupported.append(("style.css", decl_line, f"{name}: {value}",
                                         "keyframe property is not animated", "skipped"))
        plans: list[tuple[int, list[float], float, list[float]]] = []
        for name, prop in ANIMATED_PROPERTIES:
            if name not in present:
                continue
            values: list[float] = []
            gap = False
            for stop in stops:
                found = [(value, line) for declaration, value, line in stop.declarations
                         if declaration == name]
                if not found:
                    gap = True
                    break
                raw, decl_line = found[-1]
                parsed = self.keyframe_value(name, raw)
                if parsed is None:
                    self.unsupported.append(("style.css", decl_line, f"{name}: {raw}",
                                             "unsupported animated value", "property skipped"))
                    gap = True
                    break
                values.append(parsed)
            if gap or len(values) < 2:
                continue
            plans.append((prop, values, animation.duration, timing_values))
        for name, prop, reader in (
                ("rotate", 31, transform_rotate),
                ("scale", 30, transform_scale),
                ("translate_x", 75, transform_translate_x),
                ("translate_y", 76, transform_translate_y)):
            values: list[float] = []
            gap = False
            for stop in stops:
                found = [(value, line) for declaration, value, line in stop.declarations
                         if declaration == "transform"]
                if not found:
                    gap = True
                    break
                parsed = reader(Style({"transform": found[-1][0]}))
                if parsed is None:
                    gap = True
                    break
                values.append(float(parsed))
            if not gap and len(values) >= 2:
                plans.append((prop, values, animation.duration, timing_values))
        for name, prop in COLOR_ANIMATED_PROPERTIES:
            if name not in present:
                continue
            values: list[float] = []
            gap = False
            for stop in stops:
                found = [(value, line) for declaration, value, line in stop.declarations
                         if declaration == name]
                if not found:
                    gap = True
                    break
                raw, decl_line = found[-1]
                parsed = parse_color(raw)
                if parsed is None:
                    self.unsupported.append(("style.css", decl_line, f"{name}: {raw}",
                                             "unsupported animated colour", "property skipped"))
                    gap = True
                    break
                values.append(float(parsed))
            if gap or len(values) < 2:
                continue
            plans.append((prop, values, animation.duration, timing_values))
        if "border-radius" in present:
            values: list[float] = []
            gap = False
            for stop in stops:
                found = [(value, line) for declaration, value, line in stop.declarations
                         if declaration == "border-radius"]
                if not found:
                    gap = True
                    break
                raw, decl_line = found[-1]
                parsed = self.keyframe_value("border-radius", raw)
                if parsed is None:
                    self.unsupported.append(("style.css", decl_line, f"border-radius: {raw}",
                                             "unsupported animated value", "property skipped"))
                    gap = True
                    break
                values.append(parsed)
            if not gap and len(values) >= 2:
                for prop in (25, 26, 27, 28):
                    plans.append((prop, list(values), animation.duration, timing_values))
        return plans

    def list_item_marker(self, element: Element, rules: list[Rule], variables: dict[str, str],
                         code: str) -> str:
        """Wrap a list item so that its marker hangs in the space before the content.

        The marker box is pulled left by its own width, so the item content keeps its position,
        and the marker text is right-aligned against the content with a gap of half its font size.
        Markers inside the content box are drawn outside; the report says so."""
        parent = element.parent
        if not code or parent is None or parent.tag not in {"ul", "ol", "menu"}:
            return code
        depth = 0
        ancestor = parent.parent
        while ancestor is not None:
            if ancestor.tag in {"ul", "ol", "menu"}:
                depth += 1
            ancestor = ancestor.parent
        list_style = declared_style(parent, rules, variables, self.width, self.unsupported, "style.css")
        item_style = declared_style(element, rules, variables, self.width, self.unsupported, "style.css")
        raw = (item_style.get("list-style-type") or item_style.get("list-style")
               or list_style.get("list-style-type") or list_style.get("list-style"))
        known = set(LIST_MARKER_STYLES) | LIST_NUMBER_STYLES | {"none", "inside", "outside"}
        unknown = [token for token in raw.lower().split() if token not in known and not token.startswith("url(")]
        if unknown:
            self.unsupported.append(("style.css", element.line, f"list-style-type: {unknown[0]}",
                                     "marker style is not drawn; the default marker is used", "approximated"))
        if "url(" in raw.lower():
            self.unsupported.append(("style.css", element.line, "list-style-image",
                                     "image markers are not drawn; the default marker is used", "approximated"))
        kind = list_marker_kind(raw, parent.tag, depth)
        position = (item_style.get("list-style-position") or list_style.get("list-style-position")
                    or ("inside" if "inside" in raw.lower().split() else "outside")).strip().lower()
        if kind is None or kind == "none":
            return code
        if position == "inside":
            self.unsupported.append(("style.css", element.line, "list-style-position: inside",
                                     "markers inside the content box are drawn outside", "approximated"))
        items = [child for child in parent.children if isinstance(child, Element) and child.tag == "li"]
        start_text = parent.attr("start").strip()
        reverse = "reversed" in parent.attrs
        counter = int(start_text) if start_text.lstrip("-").isdigit() else (len(items) if reverse else 1)
        number = counter
        for item in items:
            value = item.attr("value").strip()
            if value.lstrip("-").isdigit():
                counter = int(value)
            if item is element:
                number = counter
                break
            counter = counter - 1 if reverse else counter + 1
        marker = list_marker_text(kind, number)
        if marker is None:
            marker = list_marker_text("disc" if parent.tag != "ol" else "decimal", number) or ""
        size = first_length(item_style, "font-size") or first_length(list_style, "font-size") or 16.0
        ink = text_color(item_style)
        key = self.key(element)
        hang = 2.4 * size
        color_arg = f", textColor = {self.color_literal(ink)}" if ink is not None else ""
        marker_node = (f'text("{self.escape(marker)}", key = "{key}-marker", size = {size:.1f}{color_arg}, '
                       f"paddingRight = {0.5 * size:.1f}, shrink = 0.0)")
        hang_node = (f'row(key = "{key}-hang", width = {hang:.1f}, marginLeft = {-hang:.1f}, '
                     f"justify = 3, shrink = 0.0, children = [{marker_node}])")
        return f'row(key = "{key}-item", children = [{hang_node}, {code}])'

    def link_message(self, element: Element, key: str) -> int | None:
        """Return the message id that a click on this link sends, or None when the link is inert.

        A `#name` link scrolls to the element with that id. A web, mail or telephone link opens
        in the system's handler. Links to other documents are not converted: they stay in the
        report and do nothing when clicked."""
        href = element.attr("href").strip()
        if not href:
            return None
        if href.startswith("#"):
            kind, target = "anchor", href[1:]
        elif re.match(r"(?i)(https?|mailto|tel):", href):
            kind, target = "url", href
        else:
            self.unsupported.append(("index.html", element.line, f'<a href="{href}">',
                                     "link target is not converted (another document, script or file URL); the link is inert",
                                     "inert"))
            return None
        self.live_next_message += 1
        self.link_actions.append((self.live_next_message, kind, target, element.line))
        return self.live_next_message

    def link_plumbing(self) -> str:
        """The click handlers for the links that link_message recorded, one per link.

        It runs after emission, so the scroll containers and the element ids of the page are known.
        Anchors need a scroll container to move; without one, or without a target, the link is
        reported and stays inert."""
        keys = list(dict.fromkeys(self.scroll_keys))
        lines: list[str] = []
        for message, kind, target, line in self.link_actions:
            if kind == "url":
                lines.append(f'        if eventMsgIs(app, {message})? {{\n'
                             f'            openUrl(app, "{self.escape(target)}")\n'
                             f'        }}\n')
                continue
            if target and target not in self.id_elements:
                self.unsupported.append(("index.html", line, f'<a href="#{target}">',
                                         "no element in this page has that id; the link is inert", "inert"))
                continue
            if not keys:
                self.unsupported.append(("index.html", line, f'<a href="#{target}">',
                                         "the page has no scroll container to move; the link is inert",
                                         "inert"))
                continue
            lines.append(f'        if eventMsgIs(app, {message})? {{\n'
                         f'            scrollOffsets.reveal(app, scrollKeys, "{self.escape(target)}")\n'
                         f'        }}\n')
        for message, statement in self.form_actions:
            body = "".join(f"            {line}\n" for line in statement.split("\n"))
            lines.append(f'        if eventMsgIs(app, {message})? {{\n{body}'
                         f'        }}\n')
        for statement in self.form_events.values():
            lines.append(f"        {statement}\n")
        return "".join(lines)

    def form_state(self, element_key: str, purpose: str, kind: str, initial: str) -> str:
        """Return the name of the Kestrel variable that keeps one control's state between frames.

        The variable is declared before view() and passed to it, so a click that changes it redraws
        the page with the new value. An element emitted again gets the same name."""
        index = self.form_index.setdefault(element_key, len(self.form_index))
        name = f"{purpose}{index}"
        self.form_states.setdefault(name, (kind, initial))
        return name

    def form_message(self, element_key: str, option: int, statement: str) -> int:
        """Return the click message of one part of a control and register the statement it runs.

        The statement is one or more lines of Kestrel. The event loop runs it next to the link
        handlers, so the next frame draws the state that the statement set."""
        slot = (element_key, option)
        message = self.form_messages.get(slot)
        if message is None:
            self.live_next_message += 1
            message = self.live_next_message
            self.form_messages[slot] = message
            # An empty statement gives the control a message without a click handler, which is what
            # makes a slider focusable.
            if statement:
                self.form_actions.append((message, statement))
        return message

    def focus_message(self, element_key: str) -> int:
        """Return a message id that lets a control take the keyboard focus and runs nothing on a click."""
        return self.form_message(element_key, 1, "")

    def view_plumbing(self) -> ScrollPlumbing:
        """Return the scroll pieces plus one parameter for each form control's state.

        The state variables are declared after the scroll state and before view(). Each frame, the
        page is drawn from their current values."""
        base = self.scroll_clamp()
        if not self.form_states:
            return base
        names = list(self.form_states)
        declared = "".join(f"let mut {name} := {self.form_states[name][1]}\n" for name in names)
        params = [base.view_param] + [f"{name} : {self.form_states[name][0]}" for name in names]
        args = [base.view_arg] + names
        imports = base.imports
        if any(kind == "SliderBinding" for kind, _ in self.form_states.values()):
            imports += "import kui.bindings.{SliderBinding}\n"
        return ScrollPlumbing(
            imports=imports,
            state=base.state + declared + "\n",
            view_param=", ".join(part for part in params if part),
            view_arg=", ".join(part for part in args if part),
            keys=base.keys,
            clamp=base.clamp,
            wheel=base.wheel,
        )

    def scroll_clamp(self) -> ScrollPlumbing:
        """Return the generated pieces that carry the scroll offsets of this page.

        Each scroll container keeps its own offset in ScrollOffsets. A wheel event moves the
        innermost container under the pointer that can still move, and each container passes
        the rest of the delta outward. A page without a scroll container gets no scroll code."""
        keys = list(dict.fromkeys(self.scroll_keys))
        if not keys:
            return ScrollPlumbing("", "", "", "", "", "", "")
        listing = ", ".join(f'"{key}"' for key in keys)
        return ScrollPlumbing(
            imports="import kui.scroll.{ScrollOffsets}\n",
            state="let mut scrollOffsets := ScrollOffsets()\n\n",
            view_param="offsets : ScrollOffsets",
            view_arg="scrollOffsets",
            keys=f"let scrollKeys := [{listing}]\n",
            clamp="    scrollOffsets.clamp(app, scrollKeys)\n",
            wheel=("        if eventIs(app, 7)? {\n"
                   "            scrollOffsets.wheel(app, scrollKeys, -eventDy(app) * 48.0, eventDx(app) * 48.0)\n"
                   "        }\n"),
        )

    def live_output(self, view: str, dom_lines: list[str], variables: dict[str, str]) -> str:
        plans = [(key, prop, values, duration, timing)
                 for key in variables for prop, values, duration, timing in self.animation_plan(key)]
        keyframe_decl, keyframe_block = keyframe_lines(plans, self.escape)
        bindable = {"button", "p", "h1", "h2", "h3", "h4", "h5", "h6", "span", "a", "li", "td", "th", "label"}
        seen: set[str] = set()
        bindings = []
        for entry in self.node_map:
            key = entry["key"]
            if key in variables and entry["tag"] in bindable and key not in seen:
                seen.add(key)
                bindings.append((key, variables[key]))
        bind_lines = "\n".join(
            f'nodeBindDomText(app, "{self.escape(key)}", {variable})'
            for key, variable in bindings
        )
        style_lines = []
        for key, variable in variables.items():
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"background-color", 40)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"background", 40)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"color", 41)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"width", 1)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"height", 2)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"font-size", 50)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"font-weight", 51)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"line-height", 52)?'
            )
            for padding_prop in (7, 8, 9, 10):
                style_lines.append(
                    f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                    f'"padding", {padding_prop})?'
                )
            for margin_prop in (11, 12, 13, 14):
                style_lines.append(
                    f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                    f'"margin", {margin_prop})?'
                )
            for border_prop in (21, 22, 23, 24):
                style_lines.append(
                    f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                    f'"border-width", {border_prop})?'
                )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"border-color", 42)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"border", 0)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"box-shadow", 0)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"opacity", 29)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"display", 0)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"cursor", 74)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"transform", 31)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"transform-origin", 154)?'
            )
            style_lines.append(
                f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                f'"transform-origin", 155)?'
            )
            for radius_prop in (25, 26, 27, 28):
                style_lines.append(
                    f'nodeBindDomStyle(app, dom, "{self.escape(key)}", {variable}, '
                    f'"border-radius", {radius_prop})?'
                )
        transition_props = [("width", 1), ("height", 2), ("opacity", 29),
                            ("font-size", 50), ("line-height", 52),
                            ("padding", 7), ("padding", 8), ("padding", 9), ("padding", 10),
                            ("margin", 11), ("margin", 12), ("margin", 13), ("margin", 14)]
        for key, variable in variables.items():
            style = self.live_styles.get(key)
            if style is None:
                continue
            for css_name, prop in transition_props:
                duration, easing = self.transition_for(style, css_name)
                if duration > 0:
                    style_lines.append(
                        f'nodeBindDomStyleTransition(app, dom, "{self.escape(key)}", '
                        f'{variable}, "{css_name}", {prop}, {kestrel_double(duration, ".6g")}, {easing})?'
                    )
        bind_lines += "\n" + "\n".join(style_lines)
        dispatch_lines = []
        for message, key in self.live_messages:
            if key in variables:
                dispatch_lines.append(
                    f'            if message == {message} {{ jsDispatch(js, '
                    f'domFindKey(dom, "{self.escape(key)}"), "click") }}'
                )
        native_click = '        let dispatchedClick := domDispatchClickEvent(app, dom, js)'
        if dispatch_lines:
            dispatch_lines = [native_click, '        if !dispatchedClick {',
                              *dispatch_lines, '        }']
        else:
            dispatch_lines = [native_click]
        input_lines = [
            '        if eventIs(app, 4)? {\n'
            '            domDispatchKeyEvent(app, dom, js, "keydown")\n'
            '        }',
            '        if eventIs(app, 5)? {\n'
            '            domDispatchKeyEvent(app, dom, js, "keyup")\n'
            '        }',
            '        if eventIs(app, 6)? {\n'
            '            domFocusedTextInput(app, dom, js)\n'
            '        }',
            '        if eventIs(app, 4)? && eventKey(app) == 8 {\n'
            '            domFocusedBackspace(app, dom, js)\n'
            '        }',
            '        if eventIs(app, 11)? {\n'
            '            domFocusedPreedit(app, dom, js)\n'
            '        }',
            '        if eventIs(app, 12)? {\n'
            '            domFocusedCommit(app, dom, js)\n'
            '        }',
        ]
        state_lines = []
        state_decls = []
        for index, (key, variable) in enumerate(variables.items()):
            state_decls.append(f'let mut hoverState{index} := false')
            state_decls.append(f'let mut focusState{index} := false')
            state_lines.append(
                f'    let hovered{index} := nodeIsHovered(app, "{self.escape(key)}")\n'
                f'    let focused{index} := nodeIsFocused(app, nodeFind(app, "{self.escape(key)}"))\n'
                f'    if hovered{index} != hoverState{index} {{\n'
                f'        if hovered{index} {{\n'
                f'            jsDispatch(js, {variable}, "mouseover")\n'
                f'            jsDispatch(js, {variable}, "mouseenter")\n'
                f'        }} else {{\n'
                f'            jsDispatch(js, {variable}, "mouseout")\n'
                f'            jsDispatch(js, {variable}, "mouseleave")\n'
                f'        }}\n'
                f'        hoverState{index} = hovered{index}\n'
                f'    }}\n'
                f'    if focused{index} != focusState{index} {{\n'
                f'        if focused{index} {{ jsDispatch(js, {variable}, "focus") }}\n'
                f'        else {{ jsDispatch(js, {variable}, "blur") }}\n'
                f'        focusState{index} = focused{index}\n'
                f'    }}\n'
                f'    domSetState(dom, {variable}, "hover", hovered{index})\n'
                f'    domSetState(dom, {variable}, "focus", focused{index})\n'
                f'    domSetState(dom, {variable}, "active", '
                f'nodeIsPressed(app, "{self.escape(key)}"))'
            )
        script = self.live_script()
        js_init = (f'let ready := jsEvalSimple(js, "{self.escape(script)}")'
                   if script.strip() else "let ready := true")
        init = "\n".join(dom_lines)
        dispatch = "\n".join(input_lines + dispatch_lines)
        state_block = "\n".join(state_lines)
        state_decls_block = "\n".join(state_decls)
        plumbing = self.view_plumbing()
        link_code = self.link_plumbing()
        body = f"""import kui.ui.{{Node, column, row, box, text, button, input, image, scroll, textSpan, SPAN_ITALIC, SPAN_UNDERLINE, SPAN_STRIKE, Matrix2D, ShadowLayer}}
{plumbing.imports}
{plumbing.state}public function view({plumbing.view_param}) : Node = {view}

let app := {self.app_create}?
{self.font_load_lines()}setLineHeightRounding(app, true)
let dom := domCreate()
{init}
let js := jsCreate(dom)
jsSetStorageFromEnv(js)
bindDom(app, dom)
jsSetViewport(js, {self.width}, {self.height}, 1.0)?
{js_init}
{bind_lines}
{plumbing.keys}{keyframe_decl}let mut jsLast := time(app)
let mut nativeLast := jsLast
{state_decls_block}
while running(app) {{
{state_block}
    beginFrame(app)
    match render(app, view({plumbing.view_arg})) {{
        RuntimeError.Io(message) => print(message),
        _ => {{}},
    }}
    domSyncNative(app, dom)
{keyframe_block}    let nativeNow := time(app)
    if animating(app) && nativeNow > nativeLast {{
        tick(app, nativeNow - nativeLast)
    }}
    nativeLast = nativeNow
    endFrame(app)
{plumbing.clamp}    while poll(app, 0.0) {{
        let message := eventMsg(app)
{plumbing.wheel}{link_code}        if eventIs(app, 4)? && eventKey(app) == 9 {{
            domFocusFromNative(app, dom)
        }}
{dispatch}
    }}
    let jsNow := time(app)
    if jsNow > jsLast {{ jsTick(js, jsNow - jsLast) }}
    jsLast = jsNow
    jsSetViewport(js, width(app), height(app), 1.0)?
    waitFrame(app)
}}
destroy(app)
jsDestroy(js)
domDestroy(dom)
"""
        return session_imports(body)

    def report_svg_gaps(self, root: Element, file: str, symbols: dict[str, Element]) -> None:
        self.unsupported.extend(svg_gap_rows(root, file, symbols))

    def convert(self) -> None:
        set_length_viewport(self.width, self.height)
        html_text = (self.source / self.html_file).read_text(encoding="utf-8")
        parser = TreeParser()
        parser.feed(html_text)
        parser.close()
        # Stylesheets apply in document order: <style> blocks and linked local files. style.css joins
        # the cascade last unless a link already names it. Line numbers in reports count the combined text.
        css_parts: list[str] = []
        style_css_linked = False
        for kind, value, line in parser.stylesheets:
            if kind == "style":
                css_parts.append(value)
                continue
            if re.match(r"[a-zA-Z][a-zA-Z0-9+.-]*:|//", value):
                self.unsupported.append(("index.html", line, f"<link href={value}>",
                                         "remote stylesheet is not fetched", "ignored"))
                continue
            sheet = (self.source / value).resolve()
            if sheet.is_file():
                style_css_linked = style_css_linked or sheet.name == "style.css"
                css_parts.append(sheet.read_text(encoding="utf-8"))
            else:
                self.unsupported.append(("index.html", line, f"<link href={value}>", "missing stylesheet", "skipped"))
        if (self.source / "style.css").exists() and not style_css_linked:
            css_parts.append((self.source / "style.css").read_text(encoding="utf-8"))
        css_text = inline_css_imports("\n".join(css_parts), self.source, self.unsupported)
        js_text = (self.source / "app.js").read_text(encoding="utf-8") if (self.source / "app.js").exists() else ""
        for line in parser.inline_scripts:
            self.unsupported.append(("index.html", line, "<script>", "inline script is not translated", "ignored"))
        def find_tag(node: Element, tag: str) -> Element | None:
            if node.tag == tag:
                return node
            for child in node.children:
                if isinstance(child, Element):
                    found = find_tag(child, tag)
                    if found is not None:
                        return found
            return None

        def find_body(node: Element) -> Element | None:
            return find_tag(node, "body")

        body = find_body(parser.root)
        self.body = body
        if body is None:
            raise SystemExit("index.html has no body")
        def warm_keys(node: Element) -> None:
            self.key(node)
            for child in node.children:
                if isinstance(child, Element):
                    warm_keys(child)
        warm_keys(body)
        self.svg_symbols: dict[str, Element] = {}
        def collect_symbols(node: Element) -> None:
            if node.tag == "symbol" and node.attr("id"):
                self.svg_symbols[node.attr("id")] = node
            for child in node.children:
                if isinstance(child, Element):
                    collect_symbols(child)
        collect_symbols(parser.root)
        self.font_faces: dict[str, list[FontFace]] = {}
        self.custom_faces: dict[str, list[CustomFace]] = {}
        self.font_calls: list[str] = []
        rules, variables, css_unsupported = parse_css(
            css_text, 0, self.keyframes, self.font_faces, self.width, color_scheme=self.color_scheme)
        for line, construct in css_unsupported:
            if construct.startswith("@font-face"):
                self.unsupported.append(("style.css", line, construct,
                                         "the @font-face rule names no family or url(); the bundled face is used",
                                         "approximated"))
            else:
                self.unsupported.append(("style.css", line, construct, "selector or at-rule is outside the subset",
                                         "ignored"))
        self.margin_overrides = {}
        self.absorbed_edges: dict[int, set[int]] = {0: set(), 2: set()}
        # Grid-area sizes for stretching grid items; see grid_stretch_sizes.
        self.stretch_sizes: dict[int, tuple[float | None, float | None]] = {}
        self.style_overrides: dict[int, dict[str, str]] = {}
        self.text_wraps: dict[int, tuple[float, float, float, float]] = {}
        self.text_wrap_used: set[int] = set()
        # The body's own top and bottom margins collapse with its first and last in-flow children,
        # as CSS 2.2 section 8.3.1 requires. The body keeps the larger value, and the child gives up its own.
        for index in (0, 2):
            self.set_margin_edge(body, rules, variables, index, self.collapse_chain(body, rules, variables, index))
        self.collapse_block_margins(body, rules, variables)
        body_style = declared_style(body, rules, variables, self.width, self.unsupported, "style.css")
        body_size = parse_length(body_style.get("font-size", "16px")) or 16.0
        body_line = body_style.get("line-height", "normal")
        body_line_ratio = line_height_ratio(body_line, body_size) if body_line != "normal" else 1.2
        set_length_font_context(body_size, body_size * (body_line_ratio or 1.2))
        self.load_font_faces()
        self.app_create = f'openWindow("{self.app_name}", {self.width}, {self.height}, 0)'
        root_fill = background(body_style, self.unsupported, "style.css", body.line)
        # `filter` on <html> applies to the viewport group.  The body is the
        # emitted root, so carry the html filter as the initial ancestor chain
        # (for generated SVG assets) and transform the final expression once.
        html_filter_ops: list[FilterOp] = []
        html_layers = FilterLayers()
        html_layer_origin = ("", "style.css", 0)
        html_element = find_tag(parser.root, "html")
        if html_element is not None:
            html_style = declared_style(html_element, rules, variables, self.width,
                                        self.unsupported, "style.css")
            raw_html_filter = html_style.get("filter", "").strip()
            if raw_html_filter:
                html_filter_ops, html_issue = parse_filter_chain(raw_html_filter)
                html_layer_file, html_layer_line = html_style.origins.get(
                    "filter", ("style.css", html_element.line))
                if html_issue is None:
                    html_layers = parse_filter_layers(raw_html_filter)
                    html_layer_origin = (f"filter: {raw_html_filter}", html_layer_file, html_layer_line)
                if html_issue is not None:
                    file, line = html_style.origins.get("filter", ("style.css", html_element.line))
                    self.unsupported.append((file, line, f"filter: {raw_html_filter}",
                                             html_issue, "ignored"))
                    html_filter_ops = []
        self.filter_chain = list(html_filter_ops)
        self.mark_state_scopes(body, rules)
        # The window is the body's containing block, so a margin on the body would sit outside the
        # box its children are laid out in, and would not narrow them. The margin is written as
        # padding on a wrapper instead, which insets the content the way a body margin does.
        root_margin = self.margin_overrides.get(id(body))
        if root_margin is None:
            root_margin = margin_edges(declared_style(body, rules, variables, self.width, self.unsupported,
                                                      "style.css"))
        self.margin_overrides[id(body)] = (0.0, 0.0, 0.0, 0.0)
        view = self.emit(body, rules, variables, 0, float(self.width), float(self.height))
        if html_filter_ops:
            view = filter_code_colors(view, html_filter_ops)
        html_label, html_file, html_line = html_layer_origin
        view = self.add_filter_layers(view, html_layers, html_label, html_file, html_line)
        self.filter_chain = []
        if not view:
            view = "column(children = [])"
        top, right, bottom, left = root_margin
        if any(root_margin):
            view = (f"column(shrink = 0.0, paddingTop = {top:.1f}, paddingRight = {right:.1f}, "
                    f"paddingBottom = {bottom:.1f}, paddingLeft = {left:.1f}, children = [{view}])")
        for line_number, raw in enumerate(js_text.splitlines(), 1):
            stripped = raw.strip()
            if stripped and not stripped.startswith("//") and not stripped.startswith("/*"):
                for pattern, label in UNSUPPORTED_WEB_APIS:
                    if re.search(pattern, raw):
                        if self.live:
                            self.unsupported.append(("app.js", line_number, stripped,
                                                     f"web API {label} is not provided by the QuickJS host",
                                                     "fails at runtime"))
                        else:
                            self.unsupported.append(("app.js", line_number, stripped,
                                                     f"web API {label} needs a runtime bridge; app.js is not translated",
                                                     "reported"))
                if self.live:
                    self.unsupported.append(("app.js", line_number, stripped,
                                             "JavaScript runs in QuickJS; DOM-to-layout and arbitrary web APIs are outside the bridge",
                                             "runtime"))
                else:
                    self.unsupported.append(("app.js", line_number, stripped, "JavaScript is not translated", "reported"))
        for element in self.walk(body):
            for attr in element.attrs:
                if attr == "draggable" and element.attr(attr).lower() == "true":
                    self.unsupported.append(("index.html", element.line, 'draggable="true"',
                                             "drag and drop is not translated", "reported"))
                if attr.startswith("on"):
                    if self.live and attr == "onclick":
                        self.unsupported.append(("index.html", element.line, f'{attr}="{element.attr(attr)}"',
                                                 "inline click handler runs in QuickJS", "runtime"))
                    else:
                        self.unsupported.append(("index.html", element.line, f'{attr}="{element.attr(attr)}"',
                                                 "inline event handler is not translated", "reported"))
        if not self.live:
            self.static_keyframe_plans = []
            for animation_key in list(self.live_styles):
                for plan in self.animation_plan(animation_key):
                    self.static_keyframe_plans.append((animation_key, *plan))
        if self.live:
            dom_lines, variables = self.live_dom(body, rules, variables)
            self.write_live_output(view, dom_lines, variables)
        else:
            self.write_output(view)
        self.write_report()

    def walk(self, element: Element):
        yield element
        for child in element.children:
            if isinstance(child, Element):
                yield from self.walk(child)

    def write_output(self, view: str) -> None:
        self.out.mkdir(parents=True, exist_ok=True)
        plans = getattr(self, "static_keyframe_plans", [])
        keyframe_decl, keyframe_block = keyframe_lines(plans, self.escape)
        plumbing = self.view_plumbing()
        link_code = self.link_plumbing()
        app = f'''import kui.ui.{{Node, column, row, box, text, button, input, image, scroll, textSpan, SPAN_ITALIC, SPAN_UNDERLINE, SPAN_STRIKE, Matrix2D, ShadowLayer}}
{plumbing.imports}
{plumbing.state}public function view({plumbing.view_param}) : Node = {view}

let app := {self.app_create}?
{self.font_load_lines()}setLineHeightRounding(app, true)
let mut lastTime := time(app)
let mut redraw := true
{plumbing.keys}{keyframe_decl}while running(app) {{
    if redraw || animating(app) || headless(app) {{
        beginFrame(app)
        match render(app, view({plumbing.view_arg})) {{
            RuntimeError.Io(message) => print(message),
            _ => {{}},
        }}
{keyframe_block}        let now := time(app)
        if animating(app) && now > lastTime {{
            tick(app, now - lastTime)
        }}
        lastTime = now
        endFrame(app)
{plumbing.clamp}        redraw = false
    }}
    let mut wait := if animating(app) || headless(app) then 16.0 else -1.0
    while poll(app, wait) {{
        wait = 0.0
        redraw = true
{plumbing.wheel}{link_code}    }}
    waitFrame(app)
}}
destroy(app)
'''
        (self.out / "app.kes").write_text(session_imports(app), encoding="utf-8")
        (self.out / "MAP.json").write_text(json.dumps(self.node_map, indent=2) + "\n", encoding="utf-8")

    def write_live_output(self, view: str, dom_lines: list[str], variables: dict[str, str]) -> None:
        self.out.mkdir(parents=True, exist_ok=True)
        (self.out / "app.kes").write_text(self.live_output(view, dom_lines, variables), encoding="utf-8")
        (self.out / "MAP.json").write_text(json.dumps(self.node_map, indent=2) + "\n", encoding="utf-8")

    def report_uncarried_text_shadows(self) -> None:
        """Report each text-shadow rule that no text node took.

        Text-shadow inherits, so one rule can reach many elements. A text node that takes
        the shadow clears the rule, and a rule on a button, on a box without text or on a
        hover state stays in the report.
        """
        for file, line, value in self.pending_text_shadows:
            if (file, line) in self.carried_text_shadows:
                continue
            entry = (file, line, f"text-shadow: {value}",
                     "no text node carries this text shadow", "ignored")
            if entry not in self.unsupported:
                self.unsupported.append(entry)
        self.pending_text_shadows = []

    def write_report(self) -> None:
        self.out.mkdir(parents=True, exist_ok=True)
        self.report_uncarried_text_shadows()
        all_text = "".join(
            child for element in self.walk(self.body) for child in element.children if isinstance(child, str)
        ) if getattr(self, "body", None) is not None else ""
        non_latin = any(ord(char) > 127 for char in all_text)
        # Styles are resolved once per use, so one construct can be recorded several times.
        unsupported = list(dict.fromkeys(self.unsupported))
        approximated = list(dict.fromkeys(self.approximations))
        lines = [
            "# Compatibility report",
            "",
            f"Source: `{self.source}`",
            f"Viewport: {self.width}x{self.height}",
            f"Font fallback: {'runtime script faces' if non_latin else 'none required'}",
            f"Converted nodes: {self.counter}",
            f"Converted tags: {', '.join(sorted(self.tags))}",
            f"Unsupported: {len(unsupported)}",
            f"Approximated: {len(approximated)}",
            "",
            "| File | Line | Construct | Reason | Fallback |",
            "|---|---:|---|---|---|",
        ]
        for file, line, construct, reason, fallback in sorted(unsupported, key=lambda item: (item[0], item[1], item[2])):
            safe = construct.replace("|", "\\|")
            lines.append(f"| {file} | {line} | `{safe}` | {reason} | {fallback} |")
        # Approximated constructs are implemented, but the engine draws them with its own
        # rendering, so they are listed apart from the unsupported ones.
        if approximated:
            lines += ["", "## Approximated", "", "| File | Line | Construct | Reason | Fallback |",
                      "|---|---:|---|---|---|"]
            for file, line, construct, reason, fallback in sorted(approximated, key=lambda item: (item[0], item[1], item[2])):
                safe = construct.replace("|", "\\|")
                lines.append(f"| {file} | {line} | `{safe}` | {reason} | {fallback} |")
        (self.out / "REPORT.md").write_text("\n".join(lines) + "\n", encoding="utf-8")


def kestrel_double(value: float, spec: str = ".17g") -> str:
    """Format a number as a Kestrel double literal: it has a decimal point and no exponent."""
    text = format(float(value), spec)
    if "e" in text or "E" in text:
        text = f"{float(value):.20f}".rstrip("0")
    if "." not in text:
        text += ".0"
    if text.endswith("."):
        text += "0"
    return text


# Keyframes of these properties are ARGB colors. The engine keeps their stops in a separate list.
COLOR_PROPERTY_IDS = frozenset({40, 41, 42, 82, 83, 84, 85})

# Every kui.session function that generated code may call. A generated program imports
# only the ones its source names.
SESSION_CALLS = (
    "openWindow", "render", "running", "beginFrame", "endFrame", "poll", "eventIs", "eventKey",
    "eventMsg", "eventDy", "eventDx", "time", "animating", "tick", "waitFrame", "destroy",
    "setLineHeightRounding", "fontLoad", "width", "height", "headless", "domCreate", "domDestroy", "domElement",
    "domSetAttribute", "domAppend", "domText", "domFindKey", "domSetState", "domAddRule",
    "domSyncNative", "domFocusFromNative", "domDispatchClickEvent", "domDispatchKeyEvent",
    "domFocusedTextInput", "domFocusedBackspace", "domFocusedPreedit", "domFocusedCommit",
    "jsCreate", "jsDestroy", "jsEvalSimple", "jsDispatch", "jsSetViewport", "jsSetStorageFromEnv",
    "jsTick", "bindDom", "nodeFind", "nodeIsFocused", "nodeIsHovered", "nodeIsPressed",
    "nodeBindDomStyle", "nodeBindDomStyleTransition", "nodeBindDomText", "nodeKeyframes",
    "nodeKeyframesColor", "nodeKeyframesTimed", "nodeKeyframesColorTimed", "eventMsgIs", "openUrl",
)


def session_imports(body: str) -> str:
    """Put the import line for the kui.session functions that body calls in front of it."""
    used = [name for name in SESSION_CALLS if re.search(rf"\b{name}\(", body)]
    return "import kui.session.{" + ", ".join(used) + "}\n" + body


def keyframe_lines(plans, escape) -> tuple[str, str]:
    """Declare each keyframe stop array and timing array, and start the animations once, on the first frame."""
    if not plans:
        return "", ""
    calls: list[str] = []
    for row, (key, prop, values, duration, timing) in enumerate(plans):
        stops = ", ".join(kestrel_double(value) for value in values)
        settings = ", ".join(kestrel_double(value, ".6g") for value in timing)
        function = "nodeKeyframesColorTimed" if prop in COLOR_PROPERTY_IDS else "nodeKeyframesTimed"
        calls.append(f"        let kfStops{row} : Array[double] = [{stops}].toArray()")
        calls.append(f"        let kfTiming{row} : Array[double] = [{settings}].toArray()")
        calls.append(f'        {function}(app, nodeFind(app, "{escape(key)}"), {prop}, kfStops{row}, '
                     f'{kestrel_double(duration, ".6g")}, kfTiming{row})?')
    block = "    if !keyframesStarted {\n" + "\n".join(calls) + "\n        keyframesStarted = true\n    }\n"
    return "let mut keyframesStarted := false\n", block


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("source")
    parser.add_argument("-o", "--out", required=True)
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=800)
    parser.add_argument("--name", default=None,
                        help="application title passed to openWindow (default: source folder name)")
    parser.add_argument("--html", default="index.html",
                        help="HTML file to convert, for example a hydrated DOM capture")
    parser.add_argument("--color-scheme", choices=("light", "dark"), default="light",
                        help="preferred color scheme for @media (prefers-color-scheme) rules")
    parser.add_argument("--live", action="store_true",
                        help="embed QuickJS and bind DOM text into the native view")
    parser.add_argument("--fluid", action="store_true",
                        help="open the app resizable and size the root and viewport-sized boxes from the live window")
    args = parser.parse_args()
    source = Path(args.source).resolve()
    out = Path(args.out).resolve()
    converter = Converter(source, out, args.width, args.height, live=args.live, app_name=args.name,
                          html_file=args.html, color_scheme=args.color_scheme, fluid=args.fluid)
    converter.convert()
    print(f"converted {source} to {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
