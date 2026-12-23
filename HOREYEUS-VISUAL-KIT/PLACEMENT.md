# HOR EYE US artwork placement

These are layout concepts. The controls and sample shortcuts appear only in the mockups.

![Dark Obsidian concept](previews/new-tab-dark.png)
![High Contrast Light concept](previews/new-tab-light.png)

## New tab

Start with **Orbit** for Dark Obsidian and **Daydream** for High Contrast Light. Use the clean files in 07-backgrounds. Keep the 640 × 56 search field and shortcut tiles centred on opaque theme surfaces. Keep artwork out of the suggestions list. At narrow widths where the corner character would be cut off, use Stardust or Drift. Eclipse and Arcade also omit the mascot.

## First run

![First run illustrations](previews/06-onboarding-light.png)

Use Hello for the first welcome, Import for bringing in bookmarks and Customise for choosing a theme. Display one transparent illustration at 240–320 px wide beside the existing text. Skip the illustration on short screens if it would push the primary action below the fold. Use Ready once when setup finishes.

## Everyday use

| Location | Suggested artwork | Display size |
| --- | --- | --- |
| Tab and media controls | volume-02/01-controls | 16–24 px |
| Bookmark collections | volume-02/04-bookmark-folders | 32–48 px |
| Download complete | volume-02/03-browser-scenes/finished | 180–240 px wide in the downloads page |
| Empty library | 05-empty-states/bookmarks | 200–260 px wide |
| Offline page | 04-error-pages/offline | 220–280 px wide, above retry instructions |
| Driftline welcome | volume-03/bubblegum-mix | 144–192 px wide |

Choose the matching light or dark subfolder. Keep the full-body poses for moments with room to see them. The original laptop series remains available for legacy placements. Pair security indicators with explicit status text. Mark decorative images as decorative and give icon-only buttons accessible names. Use a static frame for reduced motion.

[Background gallery](previews/07-backgrounds-dark.png) · [Full-body character sheet](volume-03/preview-dark.png) · [Original catalogue](asset-catalog.md)

## Motion after an action

[Dark preview](volume-04-motion/placement-dark.apng) · [Light preview](volume-04-motion/placement-light.apng)

![Motion placement concepts](volume-04-motion/placement-dark.png)

Each example represents a separate moment. Use one cue at the point of action. The previews group them together for review. The APNGs play once at 25 frames per second. Every PNG in volume-04-motion shows the matching final pose for reduced motion or limited animation support.

| File stem | Trigger and placement | Suggested size | Duration |
| --- | --- | --- | --- |
| welcome-wave | On the first welcome screen, beside the introduction. Keep the primary action available immediately. | 180–226 px | 1 s |
| import-bloom | After a successful import, above the number of items added. Keep error and partial import messages separate. | 160–210 px | 1 s |
| bookmark-saved | In the address bar after a bookmark is saved. Keep the filled bookmark visible while saved. | 24 px | 440 ms |
| download-complete | Beside the completed file in Downloads. Keep the filename visible. | 24–32 px | 440 ms |
| link-copied | In the copy action slot once the clipboard write succeeds. | 24 px | 440 ms |
| tab-restored | Beside the confirmation after reopening a closed tab. Keep the site favicon in the tab. | 24 px | 440 ms |

The two character animations have transparent backgrounds. The small icons have separate dark and light exports. Reserve the full icon box before playback to prevent movement of neighbouring controls. Use the same text and accessible labels with the stills. Avoid replaying the welcome animation on every new tab.
