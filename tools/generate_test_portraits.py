"""Download sample portrait images and convert them for e-paper display."""
import os
import sys
sys.path.insert(0, os.path.dirname(__file__))

from PIL import Image, ImageDraw, ImageFont, ImageEnhance
from img2epd import convert_image

# Create a simple test portrait (silhouette) for demo
def create_test_portrait(output_path, initials="EM"):
    """Create a simple silhouette-style portrait for testing."""
    img = Image.new('L', (80, 100), 255)
    draw = ImageDraw.Draw(img)

    # Head (circle)
    draw.ellipse([22, 8, 58, 48], fill=0)

    # Neck
    draw.rectangle([33, 48, 47, 58], fill=0)

    # Shoulders (arc)
    draw.ellipse([-10, 45, 90, 130], fill=0)

    # Cut off bottom part clean
    draw.rectangle([0, 100, 80, 130], fill=255)

    # Add initials in white on the chest area
    try:
        font = ImageFont.truetype("arial.ttf", 14)
    except:
        font = ImageFont.load_default()
    
    # Draw initials centered on chest
    bbox = draw.textbbox((0, 0), initials, font=font)
    tw = bbox[2] - bbox[0]
    th = bbox[3] - bbox[1]
    draw.text(((80 - tw) // 2, 70), initials, fill=255, font=font)

    img.save(output_path)
    return output_path


# Generate test portraits for first few quotes
portraits = [
    ("SJ", "Steve Jobs"),
    ("EM", "Elon Musk"),
    ("AE", "Albert Einstein"),
    ("ER", "Eleanor Roosevelt"),
    ("AR", "Aristotle"),
    ("CP", "Chinese Proverb"),
    ("WC", "Winston Churchill"),
    ("TR", "Theodore Roosevelt"),
    ("TB", "Tony Robbins"),
    ("ZZ", "Zig Ziglar"),
    ("TR", "Theodore Roosevelt"),
    ("CS", "C.S. Lewis"),
    ("SJ", "Steve Jobs"),
    ("JT", "J.R.R. Tolkien"),
    ("CO", "Confucius"),
    ("AE", "Albert Einstein"),
    ("JL", "John Lennon"),
    ("BU", "Buddha"),
    ("BW", "Booker T. Washington"),
    ("OW", "Oprah Winfrey"),
]

os.makedirs("d:/epaper/data/images", exist_ok=True)
temp_dir = "d:/epaper/tools/temp"
os.makedirs(temp_dir, exist_ok=True)

print("Generating test portraits...")
for i, (initials, name) in enumerate(portraits, 1):
    temp_path = f"{temp_dir}/{i}.png"
    output_path = f"d:/epaper/data/images/{i}.bin"
    create_test_portrait(temp_path, initials)
    convert_image(temp_path, output_path)
    print(f"  {i}. {name} ({initials})")

print(f"\nDone! Generated {len(portraits)} portrait bitmaps")
print("These are placeholder silhouettes with initials.")
print("\nTo use REAL photos, place portrait images in tools/portraits/")
print("named 1.jpg, 2.jpg, etc. and run:")
print("  python tools/img2epd.py --all tools/portraits/ data/images/")
