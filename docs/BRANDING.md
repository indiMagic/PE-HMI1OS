<img src="brand/logo-horizontal.png" alt="EmbrinOS" width="320">

# EmbrinOS branding standard

Every EmbrinOS document, and the system itself, follows this.

## Ownership

| | |
|---|---|
| Product | EmbrinOS |
| Author | Indeep Sidhu |
| Company | Codewave Labs, Canada |
| Email | indeep@indeepsidhu.com |

## Logo

Four rounded tiles of two sizes (a large one with its top left corner cut, a tall one, a wide one and a small square), and the name with **Embrin** in semibold
and **OS** in regular (Inter).

| File in `docs/brand/` | Use |
|---|---|
| `logo.png` | Stacked, on light backgrounds |
| `logo-horizontal.png` | Headers and page tops |
| `logo-horizontal-white.png` | On dark backgrounds, such as covers |
| `mark.png` | Small spaces, page corners |

| Colour | Value |
|---|---|
| EmbrinOS blue | `#0B5FFF` |
| EmbrinOS navy | `#0C1D3A` |

Do not stretch, recolour or redraw the logo. The files come from `python tools/make-logo.py`.

## Rules

1. **Start-up:** the system shows the logo on a white screen for 2 seconds before anything else
   (`kernel/services/splash/`).
2. **PDF documents:** a graphical cover page with the logo, title, version, date, author, company
   and email; the logo on the pages that follow.
3. **Markdown documents:** the horizontal logo at the top and the author line under the title.
4. New documents are added to `tools/make-docs.py`, which builds every PDF with these covers.
