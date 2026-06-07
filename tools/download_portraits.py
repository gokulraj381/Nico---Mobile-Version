"""Download real portrait images from Wikipedia and convert for e-paper."""
import os
import sys
import urllib.request
import json

sys.path.insert(0, os.path.dirname(__file__))
from img2epd import convert_image

PORTRAITS_DIR = "d:/epaper/tools/portraits"
OUTPUT_DIR = "d:/epaper/data/images"

# Quote order matches quotes.txt
people = [
    "Steve Jobs",
    "Elon Musk",
    "Albert Einstein",
    "Eleanor Roosevelt",
    "Aristotle",
    None,  # Chinese Proverb - use generic
    "Winston Churchill",
    "Theodore Roosevelt",
    "Tony Robbins",
    "Zig Ziglar",
    "Theodore Roosevelt",
    "C. S. Lewis",
    "Steve Jobs",
    "J. R. R. Tolkien",
    "Confucius",
    "Albert Einstein",
    "John Lennon",
    "Gautama Buddha",
    "Booker T. Washington",
    "Oprah Winfrey",
]


def get_wikipedia_image(person_name):
    """Get the main image URL from Wikipedia for a person."""
    # Use Wikipedia API to get page images
    title = person_name.replace(" ", "_")
    url = (
        f"https://en.wikipedia.org/api/rest_v1/page/summary/{title}"
    )

    try:
        req = urllib.request.Request(url, headers={"User-Agent": "EPaperQuotes/1.0"})
        with urllib.request.urlopen(req, timeout=10) as response:
            data = json.loads(response.read().decode())
            if "thumbnail" in data:
                return data["thumbnail"]["source"]
    except Exception as e:
        print(f"    Wikipedia API failed: {e}")

    return None


def download_image(url, output_path):
    """Download an image from URL."""
    try:
        req = urllib.request.Request(url, headers={"User-Agent": "EPaperQuotes/1.0"})
        with urllib.request.urlopen(req, timeout=15) as response:
            with open(output_path, 'wb') as f:
                f.write(response.read())
        return True
    except Exception as e:
        print(f"    Download failed: {e}")
        return False


def main():
    os.makedirs(PORTRAITS_DIR, exist_ok=True)
    os.makedirs(OUTPUT_DIR, exist_ok=True)

    print("Downloading portrait images from Wikipedia...\n")

    for i, person in enumerate(people, 1):
        if person is None:
            print(f"  {i}. Chinese Proverb - skipping (no person)")
            continue

        print(f"  {i}. {person}...", end=" ")

        # Check if already downloaded
        portrait_path = os.path.join(PORTRAITS_DIR, f"{i}.jpg")
        output_path = os.path.join(OUTPUT_DIR, f"{i}.bin")

        if os.path.exists(output_path) and os.path.getsize(output_path) == 1000:
            # Re-download anyway for real photos
            pass

        img_url = get_wikipedia_image(person)
        if not img_url:
            print("NO IMAGE FOUND")
            continue

        if download_image(img_url, portrait_path):
            try:
                convert_image(portrait_path, output_path)
                print("OK")
            except Exception as e:
                print(f"CONVERT FAILED: {e}")
        else:
            print("DOWNLOAD FAILED")

    print("\nDone! Run 'pio run -t uploadfs' to upload to device.")


if __name__ == "__main__":
    main()
