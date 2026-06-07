"""Retry failed portrait downloads with delays."""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from download_portraits import get_wikipedia_image, download_image, people, PORTRAITS_DIR, OUTPUT_DIR
from img2epd import convert_image

os.makedirs(PORTRAITS_DIR, exist_ok=True)
os.makedirs(OUTPUT_DIR, exist_ok=True)

# Check which ones are missing or still placeholder (1000 bytes from silhouette)
failed = []
for i, person in enumerate(people, 1):
    if person is None:
        continue
    output_path = os.path.join(OUTPUT_DIR, f"{i}.bin")
    portrait_path = os.path.join(PORTRAITS_DIR, f"{i}.jpg")
    if not os.path.exists(portrait_path):
        failed.append((i, person))

if not failed:
    print("All portraits already downloaded!")
else:
    print(f"Retrying {len(failed)} failed downloads with delays...\n")
    for i, person in failed:
        print(f"  {i}. {person}...", end=" ")
        time.sleep(3)  # Rate limit delay

        portrait_path = os.path.join(PORTRAITS_DIR, f"{i}.jpg")
        output_path = os.path.join(OUTPUT_DIR, f"{i}.bin")

        img_url = get_wikipedia_image(person)
        if not img_url:
            print("NO IMAGE")
            continue

        time.sleep(1)
        if download_image(img_url, portrait_path):
            try:
                convert_image(portrait_path, output_path)
                print("OK")
            except Exception as e:
                print(f"FAILED: {e}")
        else:
            print("FAILED")

print("\nDone!")
