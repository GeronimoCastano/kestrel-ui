"""Vector paint for CSS gradient backgrounds that exceed the node gradient subset."""
from __future__ import annotations

import math
import re

try:
    from PIL import Image
except Exception:
    Image = None


def _split(value: str, delimiter: str = ",") -> list[str]:
    parts: list[str] = []
    depth = 0
    start = 0
    for at, char in enumerate(value):
        if char == "(":
            depth += 1
        elif char == ")":
            depth -= 1
        elif char == delimiter and depth == 0:
            parts.append(value[start:at])
            start = at + 1
    parts.append(value[start:])
    return [part.strip() for part in parts if part.strip()]


def _hsl_rgba(token: str):
    match = re.match(r"hsla?\(([^)]+)\)", token)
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
        hue = (float(parts[0].replace("deg", "")) % 360.0) / 360.0
        saturation = max(0.0, min(1.0, float(parts[1].rstrip("%")) / 100.0))
        lightness = max(0.0, min(1.0, float(parts[2].rstrip("%")) / 100.0))
        alpha = float(alpha_text.rstrip("%")) / (100.0 if alpha_text and alpha_text.endswith("%") else 1.0) if alpha_text else 1.0
    except ValueError:
        return None
    if saturation == 0.0:
        value = int(round(lightness * 255.0))
        return (value, value, value, max(0.0, min(1.0, alpha)))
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
    return tuple(int(round(channel(value) * 255.0)) for value in (hue + 1.0 / 3.0, hue, hue - 1.0 / 3.0)) + (max(0.0, min(1.0, alpha)),)


def _color(token: str):
    token = token.strip().lower()
    hsl = _hsl_rgba(token)
    if hsl is not None:
        return hsl
    if token == "transparent":
        return (0, 0, 0, 0.0)
    if token.startswith("#"):
        raw = token[1:]
        if len(raw) in {3, 4}:
            raw = "".join(char * 2 for char in raw)
        if len(raw) == 6:
            raw += "ff"
        if len(raw) != 8:
            return None
        try:
            return (int(raw[0:2], 16), int(raw[2:4], 16), int(raw[4:6], 16), int(raw[6:8], 16) / 255.0)
        except ValueError:
            return None
    match = re.match(r"rgba?\(([^)]*)\)", token)
    if match:
        body = match.group(1).strip()
        if "/" in body:
            main, alpha_text = body.split("/", 1)
            pieces = [piece for piece in re.split(r"[\s,]+", main.strip()) if piece]
        else:
            pieces = [piece for piece in re.split(r"[\s,]+", body) if piece]
            alpha_text = pieces[3] if len(pieces) > 3 else None
        if len(pieces) < 3:
            return None
        try:
            channels = []
            for piece in pieces[:3]:
                number = float(piece.rstrip("%"))
                channels.append(number * 2.55 if piece.endswith("%") else number)
            if alpha_text:
                alpha = float(alpha_text.rstrip("%"))
                alpha = alpha / 100.0 if alpha_text.endswith("%") else alpha
            else:
                alpha = 1.0
        except ValueError:
            return None
        return (max(0, min(255, int(round(channels[0])))), max(0, min(255, int(round(channels[1])))),
                max(0, min(255, int(round(channels[2])))), max(0.0, min(1.0, alpha)))
    named = {"white": (255, 255, 255, 1.0), "black": (0, 0, 0, 1.0),
             "red": (255, 0, 0, 1.0), "blue": (0, 0, 255, 1.0),
             "green": (0, 128, 0, 1.0), "gray": (128, 128, 128, 1.0),
             "grey": (128, 128, 128, 1.0)}
    return named.get(token)


def _stops(body: str, scale: float, extend: bool = True):
    prelude = []
    tokens = _split(body)
    if tokens and not re.match(r"^(#|rgba?\(|hsla?\(|white|black|red|blue|green|gray|grey|transparent)", tokens[0].strip().lower()):
        prelude.append(tokens.pop(0))
    parsed = []
    for token in tokens:
        match = re.match(r"(#[0-9a-fA-F]{3,8}|(?:rgba?|hsla?)\([^)]*\)|\b(?:white|black|red|blue|green|gray|grey|transparent)\b)(.*)", token, re.I)
        if not match:
            continue
        color = _color(match.group(1))
        if color is None:
            continue
        positions = re.findall(r"(-?[0-9.]+)(%|px|deg)?", match.group(2))
        values = []
        for number, unit in positions:
            try:
                value = float(number)
            except ValueError:
                continue
            if unit == "%":
                values.append(value * scale / 100.0)
            elif unit == "deg":
                # A conic stop is an angle, and the conic scale is one full turn.
                values.append(value * scale / 360.0)
            else:
                values.append(value)
        if not values:
            values = []
        parsed.append((color, values))
    if not parsed:
        return None, []
    if not any(values for stop_color, values in parsed):
        for index, (stop_color, values) in enumerate(parsed):
            values.append(scale * index / max(len(parsed) - 1, 1))
    previous = 0.0
    for index, (stop_color, values) in enumerate(parsed):
        if values:
            previous = values[-1]
            continue
        if index == 0:
            values.append(0.0)
        elif index == len(parsed) - 1:
            values.append(scale)
        else:
            following = None
            for later in range(index + 1, len(parsed)):
                if parsed[later][1]:
                    following = parsed[later][1][0]
                    break
            values.append((previous + following) * 0.5 if following is not None else previous)
        previous = values[-1]
    resolved = []
    previous = 0.0
    for color, values in parsed:
        start = max(values[0], previous)
        end = max(values[1], start) if len(values) > 1 else start
        resolved.append((color, start, end))
        previous = end
    if extend and len(resolved) >= 2 and resolved[-1][2] < scale:
        color, start, _end = resolved[-1]
        resolved[-1] = (color, start, scale)
    return " ".join(prelude), resolved


_KEYWORD_POSITION = {"left": 0.0, "center": 0.5, "right": 1.0, "top": 0.0, "bottom": 1.0}


def _centre(prelude: str) -> tuple[float, float]:
    """Gradient centre from the `at` clause of the prelude, or the middle of the box.

    Percentages in colour stops must not move the centre, so only the prelude is read.
    """
    match = re.search(r"\bat\s+([^,]+)$", prelude.strip())
    if not match:
        return 0.5, 0.5
    words = match.group(1).split()
    values = []
    for word in words[:2]:
        if word.endswith("%"):
            values.append(float(word[:-1]) / 100.0)
        elif word in _KEYWORD_POSITION:
            values.append(_KEYWORD_POSITION[word])
        else:
            break
    if not values:
        return 0.5, 0.5
    if len(values) == 1:
        if words[0] in {"top", "bottom"}:
            return 0.5, values[0]
        return values[0], 0.5
    if words[0] in {"top", "bottom"} and words[1] in {"left", "right", "center"}:
        return _KEYWORD_POSITION[words[1]], _KEYWORD_POSITION[words[0]]
    return values[0], values[1]


def _layers(background: str):
    layers = []
    index = 0
    while True:
        found = re.search(r"(repeating-radial|repeating-linear|repeating-conic|radial|linear|conic)-gradient\(", background[index:])
        if not found:
            break
        kind = found.group(1)
        start = index + found.start()
        open_at = index + found.end() - 1
        depth = 0
        end = len(background)
        for at in range(open_at, len(background)):
            if background[at] == "(":
                depth += 1
            elif background[at] == ")":
                depth -= 1
                if depth == 0:
                    end = at + 1
                    break
        layers.append((kind, background[open_at + 1:end - 1]))
        index = end
    return layers


def _gradient_id(index: int) -> str:
    return f"g{index}"


def _gradient_points(stops):
    points = []
    for color, start, end in stops:
        points.append((color, start))
        if end > start + 1e-9:
            points.append((color, end))
    return points


def _sample_points(points, position):
    if not points:
        return (0, 0, 0, 0.0)
    if position <= points[0][1]:
        return points[0][0]
    for index in range(1, len(points)):
        color, end = points[index]
        if position <= end:
            prev, start = points[index - 1]
            span = max(end - start, 1e-9)
            t = min(max((position - start) / span, 0.0), 1.0)
            return tuple(prev[channel] + (color[channel] - prev[channel]) * t for channel in range(4))
    return points[-1][0]


def _dense_stops(stops, count=32):
    points = _gradient_points(stops)
    if len(points) < 2:
        return []
    largest = max(points[-1][1], 1e-9)
    dense = []
    for index in range(count + 1):
        position = largest * index / count
        dense.append((_sample_points(points, position), position))
    return dense


def _linear_geometry(prelude: str, width: float, height: float) -> tuple[float, float]:
    """Return (angle in degrees, gradient line length) for a linear prelude."""
    angle_match = re.search(r"(-?[0-9.]+)deg", prelude)
    angle = float(angle_match.group(1)) if angle_match else (90.0 if "to right" in prelude else 180.0)
    if "to right" in prelude:
        angle = 90.0
    elif "to left" in prelude:
        angle = 270.0
    elif "to top" in prelude:
        angle = 0.0
    rad = math.radians(angle)
    return angle, abs(width * math.sin(rad)) + abs(height * math.cos(rad))


def paint_svg(background: str, width: float, height: float, radius: float = 0.0,
              colour_transform=None) -> str | None:
    """Vector paint for one CSS gradient layer.

    `colour_transform` filters each sampled colour instead of the author's stop
    colours. A filter matrix can push a stop outside [0, 1]; clamping the stop
    first would bend the interpolated gradient, while Chromium clamps pixels.
    """
    if "gradient(" not in background:
        return None
    layers = _layers(background)
    if not layers:
        return None
    w, h = max(width, 1.0), max(height, 1.0)
    defs = []
    body = []
    for order, (kind, args) in enumerate(reversed(layers)):
        ident = _gradient_id(order)
        scale = 1.0 if kind in {"conic", "repeating-conic"} else max(w, h)
        if kind in {"linear", "repeating-linear"}:
            # CSS percentages on a linear gradient measure the gradient line,
            # not the box's longer side, so the line length is needed first.
            probe, _ = _stops(args, 1.0, extend=not kind.startswith("repeating"))
            scale = _linear_geometry(probe, w, h)[1]
        prelude, stops = _stops(args, scale, extend=not kind.startswith("repeating"))
        if not stops:
            continue
        if kind in {"linear", "repeating-linear"}:
            angle, span = _linear_geometry(prelude, w, h)
            rad = math.radians(angle)
            dx, dy = math.sin(rad), -math.cos(rad)
            x1, y1 = w / 2 - dx * span / 2, h / 2 - dy * span / 2
            x2, y2 = w / 2 + dx * span / 2, h / 2 + dy * span / 2
            if kind == "linear":
                defs.append(f'<linearGradient id="{ident}" color-interpolation="sRGB" gradientUnits="userSpaceOnUse" x1="{x1:.2f}" y1="{y1:.2f}" x2="{x2:.2f}" y2="{y2:.2f}">')
                dense = _dense_stops(stops, count=128 if colour_transform is not None else 32)
                for color, position in dense:
                    if colour_transform is not None:
                        color = colour_transform(color)
                    defs.append(f'<stop offset="{position / max(span, 1.0):.5f}" stop-color="rgb({int(color[0])},{int(color[1])},{int(color[2])})" stop-opacity="{color[3]:.4f}"/>')
                defs.append("</linearGradient>")
                rx = f' rx="{min(radius, w / 2, h / 2):.2f}"' if radius > 0.0 else ""
                body.append(f'<rect width="{w:.2f}" height="{h:.2f}"{rx} fill="url(#{ident})"/>')
            else:
                period = max(stops[-1][2], 1.0)
                stripes = []
                step = max(0.75, period / 32.0)
                value = 0.0
                while value < period:
                    color = next((item[0] for item in stops if item[1] <= value <= item[2]), stops[-1][0])
                    stripes.append((value, color))
                    value += step
                body.append('<g transform="translate({:.2f},{:.2f}) rotate({:.2f})">'.format(w / 2, h / 2, angle - 90.0))
                extent = math.hypot(w, h)
                segments = [(color, start, end) for color, start, end in stops
                            if end > start + 1e-6]
                flat = bool(segments) and segments[0][1] <= 1e-6 and abs(segments[-1][2] - period) <= 1e-6
                if flat:
                    offset = -extent / 2 - period
                    while offset < extent / 2 + period:
                        for color, start, end in segments:
                            body.append(f'<rect x="{offset + start:.2f}" y="{-extent / 2:.2f}" width="{end - start + 0.2:.2f}" height="{extent:.2f}" fill="rgb({int(color[0])},{int(color[1])},{int(color[2])})" fill-opacity="{color[3]:.4f}"/>')
                        offset += period
                else:
                    for value, color in stripes:
                        body.append(f'<rect x="{-extent / 2 + value:.2f}" y="{-extent / 2:.2f}" width="{step + 0.2:.2f}" height="{extent:.2f}" fill="rgb({int(color[0])},{int(color[1])},{int(color[2])})" fill-opacity="{color[3]:.4f}"/>')
                body.append("</g>")
        elif kind in {"conic", "repeating-conic"}:
            from_match = re.search(r"from\s+(-?[0-9.]+)deg", prelude)
            start = math.radians(float(from_match.group(1)) if from_match else 0.0)
            center_x, center_y = _centre(prelude)
            cx, cy = w * center_x, h * center_y
            extent = math.hypot(w, h) * 1.5
            points = _gradient_points(stops)
            period = 1.0
            if kind == "repeating-conic" and stops:
                period = max(stops[-1][2], 1e-6)
            steps = 720
            body.append('<g>')
            for index in range(steps):
                a0 = start + (index / steps) * 2.0 * math.pi
                a1 = start + ((index + 2.0) / steps) * 2.0 * math.pi
                mid = (index + 0.5) / steps
                if kind == "repeating-conic":
                    mid = mid % period
                color = _sample_points(points, mid)
                p0 = (cx + math.sin(a0) * extent, cy - math.cos(a0) * extent)
                p1 = (cx + math.sin(a1) * extent, cy - math.cos(a1) * extent)
                body.append(f'<path d="M {cx:.2f} {cy:.2f} L {p0[0]:.2f} {p0[1]:.2f} L {p1[0]:.2f} {p1[1]:.2f} Z" fill="rgb({int(color[0])},{int(color[1])},{int(color[2])})" fill-opacity="{color[3]:.4f}"/>')
            body.append('</g>')
        elif kind in {"radial", "repeating-radial"}:
            center_x, center_y = _centre(prelude)
            cx, cy = w * center_x, h * center_y
            if kind == "radial":
                # Farthest-corner ray, the CSS default for an ellipse-free circle.
                rx = math.hypot(max(cx, w - cx), max(cy, h - cy))
                defs.append(f'<radialGradient id="{ident}" color-interpolation="sRGB" gradientUnits="userSpaceOnUse" cx="{cx:.2f}" cy="{cy:.2f}" r="{rx:.2f}">')
                dense = _dense_stops(stops, count=128 if colour_transform is not None else 32)
                for color, position in dense:
                    if colour_transform is not None:
                        color = colour_transform(color)
                    defs.append(f'<stop offset="{min(position / max(rx, 1.0), 1.0):.5f}" stop-color="rgb({int(color[0])},{int(color[1])},{int(color[2])})" stop-opacity="{color[3]:.4f}"/>')
                defs.append("</radialGradient>")
                rx = f' rx="{min(radius, w / 2, h / 2):.2f}"' if radius > 0.0 else ""
                body.append(f'<rect width="{w:.2f}" height="{h:.2f}"{rx} fill="url(#{ident})"/>')
            else:
                period = max(stops[-1][2], 1.0)
                max_radius = math.hypot(max(cx, w - cx), max(cy, h - cy))
                ring = max_radius
                step = 0.7
                while ring > 0.0:
                    phase = (max_radius - ring) % period
                    color = next((item[0] for item in stops if item[1] <= phase <= item[2]), stops[-1][0])
                    body.append(f'<circle cx="{cx:.2f}" cy="{cy:.2f}" r="{ring:.2f}" fill="rgb({color[0]},{color[1]},{color[2]})" fill-opacity="{color[3]:.4f}"/>')
                    ring -= step
    if not body:
        return None
    return (f'<svg xmlns="http://www.w3.org/2000/svg" color-interpolation="sRGB" width="{w * 2:.2f}" height="{h * 2:.2f}" viewBox="0 0 {w:.2f} {h:.2f}">'
            f'<defs>{"".join(defs)}</defs><g>{"".join(body)}</g></svg>')


def paint_png(background: str, width: float, height: float, radius: float, path) -> bool:
    try:
        import numpy as np
        from PIL import Image, ImageDraw
    except Exception:
        return False
    layers = _layers(background)
    if not layers:
        return False
    scale = 3
    w, h = max(float(width), 1.0), max(float(height), 1.0)
    ww, hh = max(1, int(round(w * scale))), max(1, int(round(h * scale)))
    yy, xx = np.mgrid[0:hh, 0:ww]
    x = (xx + 0.5) / scale
    y = (yy + 0.5) / scale
    out = np.zeros((hh, ww, 4), dtype=np.float64)

    def resolve(stops, basis, extend=True):
        resolved = []
        previous = 0.0
        for color, raw_start, raw_end in stops:
            start = raw_start * basis if raw_start <= 1.0 else raw_start
            end = raw_end * basis if raw_end <= 1.0 else raw_end
            start = max(start, previous)
            end = max(end, start)
            resolved.append((color, start, end))
            previous = end
        if extend and resolved and resolved[-1][2] < basis:
            color, start, _ = resolved[-1]
            resolved[-1] = (color, start, basis)
        return resolved

    def points_of(resolved):
        points = []
        for color, start, end in resolved:
            points.append((color, start))
            if end > start + 1e-9:
                points.append((color, end))
        return points

    def sample(points, position):
        if not points:
            return (0, 0, 0, 0.0)
        if position <= points[0][1]:
            return points[0][0]
        for index in range(1, len(points)):
            color, end = points[index]
            if position <= end:
                prev, start = points[index - 1]
                span = max(end - start, 1e-9)
                t = min(max((position - start) / span, 0.0), 1.0)
                return tuple(prev[channel] + (color[channel] - prev[channel]) * t for channel in range(4))
        return points[-1][0]

    for kind, args in reversed(layers):
        prelude, stops = _stops(args, 1.0, extend=not kind.startswith("repeating"))
        if not stops:
            continue
        if kind in {"linear", "repeating-linear"}:
            angle_match = re.search(r"(-?[0-9.]+)deg", prelude)
            angle = float(angle_match.group(1)) if angle_match else (90.0 if "to right" in prelude else 180.0)
            if "to right" in prelude:
                angle = 90.0
            elif "to left" in prelude:
                angle = 270.0
            elif "to top" in prelude:
                angle = 0.0
            rad = math.radians(angle)
            dx, dy = math.sin(rad), -math.cos(rad)
            span = abs(w * dx) + abs(h * dy)
            resolved = resolve(stops, span, extend=kind != "repeating-linear")
            points = points_of(resolved)
            position = ((x - w / 2) * dx + (y - h / 2) * dy) + span / 2
            period = resolved[-1][2] if resolved else span
            if kind == "repeating-linear":
                phase = np.mod(position, max(period, 1e-6))
                rgb = np.zeros((hh, ww, 4))
                for color, start, end in resolved:
                    mask = (phase >= start) & (phase <= end)
                    rgb[mask] = color
            else:
                rgb = np.zeros((hh, ww, 4))
                flat = position.ravel()
                values = np.array([sample(points, float(pos)) for pos in flat])
                rgb = values.reshape(hh, ww, 4)
        elif kind in {"radial", "repeating-radial"}:
            fx, fy = _centre(prelude)
            center_x = fx * w
            center_y = fy * h
            # The gradient ray is the farthest-corner distance. It must not reuse `radius`,
            # which is the box's corner radius for the mask at the end of this function.
            ray = math.hypot(max(center_x, w - center_x), max(center_y, h - center_y))
            resolved = resolve(stops, ray, extend=kind != "repeating-radial")
            points = points_of(resolved)
            distance = np.hypot(x - center_x, y - center_y)
            if kind == "repeating-radial":
                period = resolved[-1][2] if resolved else ray
                phase = np.mod(distance, max(period, 1e-6))
                rgb = np.zeros((hh, ww, 4))
                for color, start, end in resolved:
                    mask = (phase >= start) & (phase <= end)
                    rgb[mask] = color
            else:
                flat = distance.ravel()
                values = np.array([sample(points, float(pos)) for pos in flat])
                rgb = values.reshape(hh, ww, 4)
        else:
            continue
        src_a = rgb[..., 3:4]
        dst_a = out[..., 3:4]
        out_a = src_a + dst_a * (1.0 - src_a)
        safe = np.where(out_a > 1e-9, out_a, 1.0)
        out[..., :3] = (rgb[..., :3] * src_a + out[..., :3] * dst_a * (1.0 - src_a)) / safe
        out[..., 3:4] = out_a

    out[..., 3] *= 255.0
    image = Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), "RGBA")
    if radius > 0.0:
        mask = Image.new("L", (ww, hh), 0)
        ImageDraw.Draw(mask).rounded_rectangle([0, 0, ww - 1, hh - 1], radius=radius * scale, fill=255)
        alpha = image.getchannel("A")
        alpha = Image.composite(alpha, Image.new("L", (ww, hh), 0), mask)
        image.putalpha(alpha)
    if hasattr(path, "write"):
        image.save(path, format="PNG")
    else:
        image.save(path)
    return True


def paint_conic_png(background: str, width: float, height: float, radius: float = 0.0):
    """Supersampled raster for a single conic gradient (no wedge seams)."""
    if Image is None or "conic-gradient" not in background:
        return None
    layer = next((entry for entry in _layers(background) if entry[0] in {"conic", "repeating-conic"}), None)
    if layer is None:
        return None
    kind, args = layer
    prelude, stops = _stops(args, 1.0, extend=not kind.startswith("repeating"))
    if not stops:
        return None
    from_match = re.search(r"from\s+(-?[0-9.]+)deg", prelude)
    start = math.radians(float(from_match.group(1)) if from_match else 0.0)
    center_x, center_y = _centre(prelude)
    points = _gradient_points(stops)
    period = 1.0
    if kind == "repeating-conic" and stops:
        period = max(stops[-1][2], 1e-6)
    scale = 4
    w = max(int(round(width)), 1) * scale
    h = max(int(round(height)), 1) * scale
    while w * h > 4_000_000 and scale > 1:
        scale -= 1
        w = max(int(round(width)), 1) * scale
        h = max(int(round(height)), 1) * scale
    image = Image.new("RGBA", (w, h))
    pixels = image.load()
    cx, cy = center_x * w, center_y * h
    for y in range(h):
        dy = (y + 0.5) - cy
        for x in range(w):
            dx = (x + 0.5) - cx
            turn = (math.atan2(dx, -dy) - start) % (2.0 * math.pi)
            position = turn / (2.0 * math.pi)
            if kind == "repeating-conic":
                # Stops live in turn units, so the repeat is a remainder, not a rescale.
                position = position % period
            r, g, b, a = _sample_points(points, position)
            pixels[x, y] = (int(r), int(g), int(b), int(a * 255))
    return image


def paint_repeating_png(background: str, width: float, height: float):
    if Image is None or not ("repeating-linear" in background or "repeating-radial" in background):
        return None
    import io
    buffer = io.BytesIO()
    if not paint_png(background, width, height, 0.0, buffer):
        return None
    buffer.seek(0)
    return Image.open(buffer).convert("RGBA")


def has_explicit_stop_positions(background: str) -> bool:
    """True when a gradient layer places a colour stop away from its default place.

    The first stop defaults to 0 and the last to 100%. Any other position, such
    as a hard stop, needs the per-pixel raster path: the native two-colour
    gradient keeps only the outer colours and drops the positions.
    """
    for _kind, args in _layers(background):
        tokens = _split(args)
        if tokens and not re.match(r"^(#|rgba?\(|hsla?\(|white|black|red|blue|green|gray|grey|transparent)",
                                   tokens[0].strip().lower()):
            tokens.pop(0)
        for index, token in enumerate(tokens):
            match = re.match(r"(#[0-9a-fA-F]{3,8}|(?:rgba?|hsla?)\([^)]*\)|\b(?:white|black|red|blue|green|gray|grey|transparent)\b)(.*)",
                             token.strip(), re.I)
            if not match:
                continue
            for position in re.findall(r"-?[0-9.]+(?:%|px|deg)?", match.group(2)):
                if index == 0 and position in {"0", "0%", "0px", "0deg"}:
                    continue
                if index == len(tokens) - 1 and position in {"100%", "1"}:
                    continue
                return True
    return False

