from PIL import Image, ImageDraw
import math
import os

os.makedirs("resources", exist_ok=True)

SIZE = 512
img = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
draw = ImageDraw.Draw(img)

# Rounded dark square background
pad = 24
radius = 96
draw.rounded_rectangle(
    [pad, pad, SIZE - pad, SIZE - pad],
    radius=radius,
    fill=(12, 17, 26, 255),
    outline=(41, 182, 246, 220),
    width=10,
)

# Subtle inner grid lines
grid_color = (255, 255, 255, 28)
inner_l, inner_r = 76, SIZE - 76
inner_t, inner_b = 92, SIZE - 92
for i in range(1, 4):
    y = inner_t + int((inner_b - inner_t) * i / 4)
    draw.line([(inner_l, y), (inner_r, y)], fill=grid_color, width=3)
for i in range(1, 5):
    x = inner_l + int((inner_r - inner_l) * i / 5)
    draw.line([(x, inner_t), (x, inner_b)], fill=grid_color, width=3)

# FFT Spectrum bars with vertical gradient feel (cyan -> blue)
bar_heights = [0.24, 0.42, 0.62, 0.48, 0.78, 0.90, 0.72, 0.56, 0.68, 0.44, 0.30]
num_bars = len(bar_heights)
gap = 12
total_w = inner_r - inner_l
bar_w = (total_w - gap * (num_bars - 1)) // num_bars
max_h = inner_b - inner_t - 18

peak_points = []
live_points = []

for i, h_ratio in enumerate(bar_heights):
    x0 = inner_l + i * (bar_w + gap)
    x1 = x0 + bar_w
    h = int(max_h * h_ratio)
    y0 = inner_b - h
    y1 = inner_b

    # Draw gradient segments
    steps = 16
    for s in range(steps):
        sy0 = y0 + int((y1 - y0) * s / steps)
        sy1 = y0 + int((y1 - y0) * (s + 1) / steps) + 1
        t = s / steps
        r = int(41 * (1 - t) + 13 * t)
        g = int(198 * (1 - t) + 71 * t)
        b = int(255 * (1 - t) + 140 * t)
        a = int(240 * (1 - 0.35 * t))
        draw.rectangle([x0, sy0, x1, min(sy1, y1)], fill=(r, g, b, a))

    # Bright top cap
    draw.rounded_rectangle([x0, y0, x1, min(y0 + 10, y1)], radius=3, fill=(130, 232, 255, 255))

    cx = (x0 + x1) // 2
    live_points.append((cx, y0))
    peak_y = max(inner_t - 6, y0 - int(22 + 16 * (0.5 + 0.5 * math.sin(i * 1.1))))
    peak_points.append((cx, peak_y))

# Draw Peak Hold line (orange/red)
if len(peak_points) > 1:
    draw.line(peak_points, fill=(255, 109, 59, 255), width=12, joint="curve")
    for px, py in peak_points:
        draw.ellipse([px - 7, py - 7, px + 7, py + 7], fill=(255, 160, 100, 255))

# Draw thin glowing baseline
draw.line([(inner_l - 6, inner_b + 4), (inner_r + 6, inner_b + 4)], fill=(41, 182, 246, 210), width=6)

# Save high-res PNG for Qt window icon
img.save("resources/pa_analyzer.png", "PNG")

# Save multi-size Windows ICO for Explorer, taskbar, Alt-Tab
ico_sizes = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
img.save("resources/pa_analyzer.ico", format="ICO", sizes=ico_sizes)
print("Generated resources/pa_analyzer.ico and resources/pa_analyzer.png successfully.")
