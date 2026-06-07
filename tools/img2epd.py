"""
Convert images to 1-bit e-paper bitmaps for Waveshare 2.7" (176x264px).
Output: raw binary files for LittleFS (176x264px, 5808 bytes each)

Usage:
    python img2epd.py <input_image> <output.bin>
    python img2epd.py --all images_folder/ output_folder/

Requirements:
    pip install Pillow

Image format: 176px wide x 264px tall, 1-bit (black=0, white=1)
Each row = 22 bytes (176 pixels / 8), MSB first
Total = 5808 bytes per image
"""

import sys
import os
from pathlib import Path

try:
    from PIL import Image, ImageEnhance, ImageFilter
except ImportError:
    print("ERROR: Pillow not installed. Run: pip install Pillow")
    sys.exit(1)

IMG_W = 176
IMG_H = 264


def convert_image(input_path, output_path, threshold=128, contrast=1.5):
    """Convert an image to 1-bit e-paper bitmap."""
    img = Image.open(input_path)

    # Convert to grayscale
    img = img.convert('L')

    # Enhance contrast for better dithering
    enhancer = ImageEnhance.Contrast(img)
    img = enhancer.enhance(contrast)

    # Resize to fit (maintain aspect ratio, then crop center)
    aspect = img.width / img.height
    target_aspect = IMG_W / IMG_H

    if aspect > target_aspect:
        # Image is wider - fit height, crop width
        new_h = IMG_H
        new_w = int(IMG_H * aspect)
    else:
        # Image is taller - fit width, crop height
        new_w = IMG_W
        new_h = int(IMG_W / aspect)

    img = img.resize((new_w, new_h), Image.LANCZOS)

    # Center crop
    left = (new_w - IMG_W) // 2
    top = (new_h - IMG_H) // 2
    img = img.crop((left, top, left + IMG_W, top + IMG_H))

    # Apply Floyd-Steinberg dithering for photo-like appearance
    img = img.convert('1')  # This applies dithering by default

    # Convert to raw bytes (e-paper format: 1=white, 0=black)
    raw = bytearray(IMG_W * IMG_H // 8)

    for y in range(IMG_H):
        for x in range(IMG_W):
            pixel = img.getpixel((x, y))
            byte_idx = y * (IMG_W // 8) + x // 8
            bit = 7 - (x % 8)
            if pixel:  # White
                raw[byte_idx] |= (1 << bit)
            # Black pixels are already 0

    # Write raw binary
    os.makedirs(os.path.dirname(output_path) if os.path.dirname(output_path) else '.', exist_ok=True)
    with open(output_path, 'wb') as f:
        f.write(raw)

    print(f"  Converted: {input_path} -> {output_path} ({len(raw)} bytes)")
    return True


def convert_all(input_folder, output_folder):
    """Convert all images in a folder, naming them 1.bin, 2.bin, etc."""
    input_path = Path(input_folder)
    extensions = {'.jpg', '.jpeg', '.png', '.bmp', '.gif', '.webp'}

    images = sorted([f for f in input_path.iterdir()
                     if f.suffix.lower() in extensions])

    if not images:
        print(f"No images found in {input_folder}")
        return

    os.makedirs(output_folder, exist_ok=True)

    print(f"Converting {len(images)} images...")
    for i, img_path in enumerate(images, 1):
        output_path = os.path.join(output_folder, f"{i}.bin")
        convert_image(str(img_path), output_path)

    print(f"\nDone! {len(images)} bitmaps saved to {output_folder}/")
    print(f"Copy these .bin files to your 'data/images/' folder")
    print(f"Then run: pio run -t uploadfs")


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        print("\nExamples:")
        print("  python img2epd.py photo.jpg data/images/1.bin")
        print("  python img2epd.py --all portraits/ data/images/")
        print("\nName files 1.bin, 2.bin, etc. matching quote order in quotes.txt")
        sys.exit(1)

    if sys.argv[1] == '--all':
        if len(sys.argv) < 4:
            print("Usage: python img2epd.py --all <input_folder> <output_folder>")
            sys.exit(1)
        convert_all(sys.argv[2], sys.argv[3])
    else:
        convert_image(sys.argv[1], sys.argv[2])


if __name__ == '__main__':
    main()
