"""The page in a real browser."""

import cramjam
import pytest
from playwright.sync_api import expect, sync_playwright

SLOW = 300_000


@pytest.fixture(scope="module")
def browser():
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch()
        yield browser
        browser.close()


@pytest.fixture
def page(browser, server):
    page = browser.new_page()
    problems = []
    page.on("pageerror", lambda error: problems.append(str(error)))
    page.goto(server.address)
    yield page
    page.close()
    assert problems == []


def choose(page, name, data):
    file = {"name": name, "mimeType": "application/octet-stream", "buffer": data}
    page.get_by_label("File", exact=True).set_input_files(file)


def download(page, folder):
    with page.expect_download() as event:
        page.get_by_role("link", name="Download").click()
    path = folder / "downloaded"
    event.value.save_as(path)
    return event.value.suggested_filename, path.read_bytes()


def test_round_trip_with_changed_settings(page, tmp_path, text):
    choose(page, "notes.txt", text)
    page.get_by_label("Processes").fill("2")
    page.get_by_label("Chunk size").select_option("16")
    page.get_by_label("Batch size").fill("3")
    page.get_by_role("button", name="Compress", exact=True).click()
    result = page.get_by_role("region", name="Result")
    expect(result).to_contain_text("Compressed", timeout=60_000)
    for words in ("2 processes", "16 KiB", "3 chunks", "MiB/s", "ms"):
        expect(result).to_contain_text(words)
    name, packed = download(page, tmp_path)
    assert name == "notes.txt.sz"
    assert bytes(cramjam.snappy.decompress(packed)) == text

    choose(page, "notes.txt.sz", packed)
    page.get_by_role("button", name="Decompress", exact=True).click()
    expect(result).to_contain_text("Decompressed", timeout=60_000)
    assert download(page, tmp_path) == ("notes.txt", text)


def test_errors_are_shown(page, text):
    choose(page, "photo.jpg", text)
    page.get_by_role("button", name="Decompress", exact=True).click()
    alert = page.get_by_role("alert")
    expect(alert).to_contain_text("photo.jpg")
    expect(alert).to_contain_text("not a Snappy framed (.sz) file")
    expect(page.get_by_role("link", name="Download")).to_be_hidden()

    page.get_by_role("button", name="Compress", exact=True).click()
    expect(page.get_by_role("link", name="Download")).to_be_visible(timeout=60_000)
    expect(alert).to_be_hidden()


def test_a_file_is_needed(page):
    page.get_by_role("button", name="Compress", exact=True).click()
    expect(page.get_by_role("alert")).to_contain_text("Choose a file")


def test_invalid_setting_is_shown(page, text):
    choose(page, "a", text)
    page.get_by_label("Processes").fill("0")
    page.get_by_role("button", name="Compress", exact=True).click()
    expect(page.get_by_role("alert")).to_contain_text("processes")


def test_file_names_are_not_read_as_html(page):
    choose(page, "<img src=x onerror=alert(1)>.txt", b"abc")
    page.get_by_role("button", name="Decompress", exact=True).click()
    expect(page.get_by_role("alert")).to_contain_text("<img src=x")
    assert page.locator("img[src=x]").count() == 0


def test_small_benchmark_shows_graphs(page):
    page.get_by_role("button", name="Run small benchmark").click()
    graphs = page.get_by_role("region", name="Benchmark").get_by_role("img")
    expect(graphs.nth(2)).to_be_visible(timeout=SLOW)
    for graph in graphs.all():
        assert graph.get_attribute("alt")
        assert graph.evaluate("async i => { await i.decode(); return i.naturalWidth }")


def test_page_fits_a_narrow_window(page):
    page.set_viewport_size({"width": 360, "height": 700})
    assert page.evaluate("document.documentElement.scrollWidth") <= 360
