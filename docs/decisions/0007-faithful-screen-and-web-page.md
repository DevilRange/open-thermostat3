# 0007 The thermostat's screen and its web page are recreated faithfully
Date: 2026-12-29.

- Same pages, layout, sizes, colours, texts, order, touch behaviour and time-outs as 3.0.0. Confirmed bugs are fixed (decision 0003).
- Graphics library: LVGL, in the original's version, so that widgets look and behave the same.
- **Proof:** the original's own code draws its pages in the emulator (`tools/re/xtui.py`). Our pages run on the PC with the same data; Verification compares the
  pictures and reports the differences per page. Limits are set per page: layout and text exact, small differences only inside replaced artwork.
- **Artwork:** the vendor's pictures and icon files are not copied into the repository. Icons and fonts come from their free original source if it can be identified
  (with licence), otherwise the closest free match is used. Pictures of the original are never published.
- New elements that the original lacks (for example the sensor fallback notice) use the same style and appear only when needed.

## Web page (it should look like the original too; it can diverge later)
- Same pages, layout, colours, texts, order and behaviour on computer and phone, in all languages and in light and dark mode if the original has them.
- Our own HTML, CSS and JavaScript, written from the spec: the vendor's page has no free licence and is not copied. Libraries it uses are taken from their own free source.
- Proof: both pages run in a browser against the same simulated thermostat; pictures and requests are compared.
- Left out: parts for the DIYLESS account, app and cloud (out of scope). Their place is closed up, not left empty.
- Our own additions (for example the sensor fallback switch) use the same style.
- Look and logic are kept apart (style in one place, texts in one place), so that a different design later does not touch the logic.

## Using the original's own data
- The firmware file is the measure for every detail: positions, colours, fonts and icon shapes are read from it, not estimated from pictures.
- **The original's artwork is not published.** The repository holds only free icons and fonts. For the comparison a build can take others from a folder of its own
  (`OT3_SCREEN_ASSETS_DIR`); with the original's the pictures must be identical pixel by pixel.

## Order for every icon, font and picture
1. **Track down the source first.** The vendor probably used free sets. Candidates: the vendor's own open repositories, LVGL's built-in fonts and symbols, the icon and font
   sets common in ESP32 and web projects.
2. A match counts only when proven: the candidate, converted with the same tool, size and settings, is equal to the data in the firmware, or the remaining difference is explained.
   Looking similar is not enough.
3. Proven and the licence allows it: use the original source file, with licence text and version in `third_party/`. The result can then be identical and public.
4. Not found, or the licence does not allow it: the public variant uses the **closest matching icon or font from a free set** (no redrawing). Same meaning, same size and
   position, similar line width and fill; preferably all from one set, so that they fit together.
- **OpenTherm symbol:** the real one is used, as the original does, taken from a public source and kept in one file so that it can be exchanged. The association
  reserves name and logo for licensed products of its members; whether the vendor is a member is not known. A public version therefore says that it is not certified by or connected
  with the OpenTherm Association, and the symbol is exchanged if the association asks.
- **Icons chosen:** free icons, fitted in line width, size and position. Eight simple signs (off, refresh, system info, built-in
  sensor, both Wi-Fi, both Bluetooth) are our own basic shapes with sizes fitted to the original; that is not the redrawing which point 4 excludes. The flame is CC BY 4.0: its author is named in
  the licence list and in the public README.
