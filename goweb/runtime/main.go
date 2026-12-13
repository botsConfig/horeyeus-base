//go:build js && wasm

// The interpreter HOR EYE US loads for <script type="text/go"> and text/x-go pages. The page shell
// puts the sources in window.horeyeusGoScripts as {name, code}; each gets its own interpreter.
package main

import (
	"fmt"
	"go/scanner"
	"go/token"
	"strings"
	"syscall/js"

	"github.com/traefik/yaegi/interp"
)

// Symbols is filled by the files `yaegi extract` generated, see generate.sh.
var Symbols = interp.Exports{}

// show puts an error where the user can see it.
func show(message string) {
	box := document().Call("createElement", "pre")
	box.Get("style").Set("cssText", "color:#b00020;white-space:pre-wrap")
	box.Set("textContent", message)
	body := document().Get("body")
	body.Call("appendChild", box)
	js.Global().Get("console").Call("error", message)
}

// run calls a script callback in its own goroutine and shows a panic instead of dying.
func run(fn func()) {
	go func() {
		defer func() {
			if r := recover(); r != nil {
				show(fmt.Sprint("Go panic: ", r))
			}
		}()
		fn()
	}()
}

type chunk struct {
	text string
	kind token.Token // the first token
}

// split cuts a script without a package clause at its top-level semicolons.
func split(src string) (chunks []chunk) {
	var s scanner.Scanner
	fset := token.NewFileSet()
	file := fset.AddFile("", fset.Base(), len(src))
	s.Init(file, []byte(src), nil, 0)
	depth, start, first := 0, 0, token.ILLEGAL
	cut := func(end int) {
		if first != token.ILLEGAL {
			chunks = append(chunks, chunk{src[start:end], first})
		}
		start, first = end, token.ILLEGAL
	}
	for {
		pos, tok, _ := s.Scan()
		if tok == token.EOF {
			break
		}
		switch tok {
		case token.LPAREN, token.LBRACK, token.LBRACE:
			depth++
		case token.RPAREN, token.RBRACK, token.RBRACE:
			depth--
		case token.SEMICOLON:
			if depth == 0 {
				// A newline or ";" ends the statement.
				cut(min(file.Offset(pos)+1, len(src)))
				continue
			}
		}
		if first == token.ILLEGAL {
			first = tok
		}
	}
	cut(len(src))
	return chunks
}

func evaluate(src string) error {
	i := interp.New(interp.Options{})
	if err := i.Use(Symbols); err != nil {
		return err
	}
	chunks := split(src)
	if len(chunks) > 0 && chunks[0].kind == token.PACKAGE {
		_, err := i.Eval(src) // package main: yaegi runs main itself
		return err
	}
	i.ImportUsed() // plain statements may leave the imports out
	for n := 0; n < len(chunks); {
		code := chunks[n].text
		// Neighbouring functions go in together, so that they can call each other.
		for isFunc := chunks[n].kind == token.FUNC; isFunc && n+1 < len(chunks) && chunks[n+1].kind == token.FUNC; n++ {
			code += chunks[n+1].text
		}
		n++
		if strings.TrimSpace(code) == "" {
			continue
		}
		if _, err := i.Eval(code); err != nil {
			return err
		}
	}
	return nil
}

func main() {
	Symbols["dom/dom"] = domSymbols
	scripts := js.Global().Get("horeyeusGoScripts")
	for n := 0; scripts.Truthy() && n < scripts.Length(); n++ {
		name, code := scripts.Index(n).Get("name").String(), scripts.Index(n).Get("code").String()
		func() {
			defer func() {
				if r := recover(); r != nil {
					show(fmt.Sprint(name, ": Go panic: ", r))
				}
			}()
			if err := evaluate(code); err != nil {
				show(name + ": " + err.Error())
			}
		}()
	}
	select {} // keep callbacks alive
}
