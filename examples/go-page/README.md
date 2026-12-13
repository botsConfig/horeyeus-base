# A web page written in Go

HOR EYE US (Linux) runs a page written entirely in Go when its address starts with `go://`.
You write no HTML and no JavaScript; `main.go` builds the page with `syscall/js`.

Build:

    GOOS=js GOARCH=wasm go build -o app.wasm

Put `app.wasm` on a web server that sends it with `Content-Type: application/wasm` and the header
`Horeyeus-Go: 1`, then open `go://host/app.wasm`. All traffic goes to https, except for localhost,
127.0.0.1 and [::1], which also need no header.

A `go://` address whose answer does not opt in with that header, or is not wasm, Go or HTML, is
opened as the normal https page.

## Go inside HTML

With the interpreter installed (`make go-runtime`), a site can also send

- `text/html`: the page's HTML and CSS are shown, no JavaScript of the page runs, and every
  `<script type="text/go">` (inline, or `src` on the same origin) is interpreted. See
  `examples/go-inline/index.html`.
- `text/x-go`: the whole page as Go source.

Scripts are plain statements or a `package main` program. They can import `dom`, `fmt`, `strings`,
`strconv`, `math`, `time`, `sort` and `encoding/json`, nothing else.

`dom`: `Get`, `All`, `Create`, `Log`, `After`, `Fetch(url, func(body string, err error))`; on an
element `Text`, `SetText`, `HTML`, `SetHTML`, `Value`, `SetValue`, `Attr`, `SetAttr`, `SetStyle`,
`AddClass`, `RemoveClass`, `Append`, `Remove`, `On(event, func())`.

Local test:

    python3 -m http.server 8000 --bind 127.0.0.1
    # open go://127.0.0.1:8000/app.wasm

The program runs with the origin of the server it came from. Do not serve files uploaded by others
with `Horeyeus-Go: 1` on an origin that holds logins: a `go://` link would run them there.

The JavaScript blocker also stops Go pages.
