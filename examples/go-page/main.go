//go:build js && wasm

// A whole web page written in Go: no HTML and no JavaScript by the author.
package main

import (
	"strconv"
	"syscall/js"
)

func main() {
	document := js.Global().Get("document")
	body := document.Get("body")
	add := func(tag, text string) js.Value {
		element := document.Call("createElement", tag)
		element.Set("textContent", text)
		body.Call("appendChild", element)
		return element
	}

	body.Set("textContent", "")
	document.Set("title", "Go page")
	add("h1", "This page is written in Go")
	counter := add("p", "Clicks: 0")
	button := add("button", "Click me")

	clicks := 0
	button.Call("addEventListener", "click", js.FuncOf(func(js.Value, []js.Value) any {
		clicks++
		counter.Set("textContent", "Clicks: "+strconv.Itoa(clicks))
		return nil
	}))

	select {} // keep the program alive so the click handler keeps working
}
