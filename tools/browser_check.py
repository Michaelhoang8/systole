"""Uses the "Shake it" page like a person would, on a computer and on a phone.

python -m http.server 8000 -d site &
python tools/browser_check.py http://localhost:8000/shake.html
FILM=docs/media/shake.webp python tools/browser_check.py http://localhost:8000/shake.html
"""

import io
import os
import sys

from playwright.sync_api import sync_playwright

url = sys.argv[1]
SLIDE = "([v]) => { const e = document.getElementById('how'); e.value = v; e.dispatchEvent(new Event('input')) }"


def look(page, width):
    wrong = []
    page.on("pageerror", lambda e: wrong.append(str(e)))
    page.goto(url)
    page.wait_for_selector("#shakes figure")
    for who in (0, 1):
        page.locator("#who span").nth(who).click()
        for what in (0, 1, 2):
            page.locator("#what span").nth(what).click()
            page.evaluate(SLIDE, [0])
            assert page.inner_text("#missed") == "0" and page.inner_text("#made") == "0"
            page.evaluate(SLIDE, [6])
            assert page.inner_text("#much").startswith("twice")
    page.locator("#who span").nth(0).click()
    page.locator("#what span").nth(0).click()
    page.evaluate(SLIDE, [0])
    assert "Looks good" in page.inner_text("#say")
    page.evaluate(SLIDE, [5])
    assert "Hold still" in page.inner_text("#say") and int(page.inner_text("#made")) > 20
    assert page.locator("#shakes figure").count() == 6 and page.locator("#dots i").count() == 48
    assert not page.is_visible("#broken")
    assert page.evaluate("document.documentElement.scrollWidth") <= width
    assert not wrong, wrong


def film(browser, path):
    from PIL import Image

    frames, page = [], browser.new_page(viewport={"width": 1240, "height": 820})

    def shoot(n, wait=70):
        for _ in range(n):
            frames.append(Image.open(io.BytesIO(page.screenshot(type="jpeg", quality=92))).convert("RGB").resize((940, 622)))
            page.wait_for_timeout(wait)

    def slide(to, n=7):
        start = page.evaluate("scrollY")
        for k in range(1, n + 1):
            page.evaluate(f"scrollTo(0, {start + (to - start) * k / n})")
            shoot(1, 20)

    page.goto(url)
    page.wait_for_selector("#shakes figure")
    page.evaluate(SLIDE, [6])
    shoot(12)
    page.evaluate(SLIDE, [0])
    slide(page.evaluate("document.querySelector('.much').getBoundingClientRect().top + scrollY - 40"))
    for v in (0, 2, 3, 4, 5, 6):
        page.evaluate(SLIDE, [v])
        shoot(7)
    slide(page.evaluate("document.querySelectorAll('section')[1].getBoundingClientRect().top + scrollY + 20"))
    shoot(1)
    frames[0].save(path, save_all=True, append_images=frames[1:], duration=[120] * (len(frames) - 1) + [2600], loop=0, quality=58, method=5)
    print(path, os.path.getsize(path) // 1024, "KB", len(frames), "frames")


with sync_playwright() as p:
    browser = p.chromium.launch()
    for width, height in ((1280, 900), (390, 844)):
        look(browser.new_page(viewport={"width": width, "height": height}), width)
        print(f"{width} wide: fine")
    if os.environ.get("FILM"):
        film(browser, os.environ["FILM"])
    browser.close()
