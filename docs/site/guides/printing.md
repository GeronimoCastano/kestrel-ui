# Printing and PDF files

An invoice, a ticket or a report often has to leave the app. `kui.print` puts an ordinary view on paper:
`savePdf` writes a PDF file, and `printView` opens the system's print dialog.

```kestrel title="invoice.kes"
--8<-- "examples/ui/print/invoice.kes"
```

The same `invoice` function draws the screen, the file and the paper. The view gets the width between the
margins as `ui.width`, and its content may be as long as it likes. Text in the file stays text: people can
select it, search for it and copy it. Lines, shapes and charts stay sharp at any size.

## The paper

`Page` holds the paper, the margins and what stands around the content:

```kestrel
Page(
    title = "Report",
    paper = Paper.Letter,
    landscape = true,
    margin = 48.0,
    header = (_page, _pages) => text("Studio Example", size = 11.0),
    footer = (page, pages) => text(f"{page} / {pages}", size = 11.0),
)
```

A unit is 1/96 inch, so text of size 14 is about 10 points high. `Paper.Size(302.0, 800.0)` is a receipt.

Paper is white. There `ui.dark` is `false` and `ui.theme` starts as `W_LIGHT`, so text and controls without
colours of their own are dark.

## Where a page ends

A page ends between two rows, cards, pictures or lines of text. Something that fits on a page is not cut
through. A text with `role = "heading"` moves to the next page with what follows it. `pageBreak()`
starts a page at a place of your choice, and takes no room on a screen.

## On a phone

`ui.saveFile` asks where the file goes on a phone too, on the device or in a cloud app. Phones also have a
print dialog, which can save a PDF.

## On Windows

Windows opens the pages in the program that shows PDF files, which has the button to print. A Linux
desktop without a desktop portal does the same.

## Test it

`savePdf` returns the number of pages, and a test writes the real file. `printView` opens no dialog in a
test. `shared` then gives the title of what was printed:

```kestrel
window.click("Print")?
assertEq(window.shared()?, "Invoice 7")
```
