//go:build js && wasm

// The "dom" package that text/go scripts import.
package main

import (
	"errors"
	"fmt"
	"reflect"
	"strconv"
	"syscall/js"
	"time"
)

// Element is one element of the page.
type Element struct{ v js.Value }

func document() js.Value { return js.Global().Get("document") }

func wrap(v js.Value) *Element {
	if v.IsNull() || v.IsUndefined() {
		return nil
	}
	return &Element{v}
}

func (e *Element) node() js.Value {
	if e == nil {
		panic("dom: no such element (dom.Get found nothing)")
	}
	return e.v
}

// Get returns the first element matching the CSS selector, or nil.
func Get(selector string) *Element { return wrap(document().Call("querySelector", selector)) }

// All returns every element matching the CSS selector.
func All(selector string) []*Element {
	list := document().Call("querySelectorAll", selector)
	out := make([]*Element, list.Length())
	for i := range out {
		out[i] = wrap(list.Index(i))
	}
	return out
}

// Create returns a new element that is not in the page yet.
func Create(tag string) *Element { return wrap(document().Call("createElement", tag)) }

func (e *Element) Text() string        { return e.node().Get("textContent").String() }
func (e *Element) SetText(s string)    { e.node().Set("textContent", s) }
func (e *Element) HTML() string        { return e.node().Get("innerHTML").String() }
func (e *Element) SetHTML(s string)    { e.node().Set("innerHTML", s) }
func (e *Element) Value() string       { return e.node().Get("value").String() }
func (e *Element) SetValue(s string)   { e.node().Set("value", s) }
func (e *Element) SetAttr(n, v string) { e.node().Call("setAttribute", n, v) }
func (e *Element) SetStyle(n, v string) {
	e.node().Get("style").Call("setProperty", n, v)
}
func (e *Element) AddClass(name string)    { e.node().Get("classList").Call("add", name) }
func (e *Element) RemoveClass(name string) { e.node().Get("classList").Call("remove", name) }
func (e *Element) Append(child *Element)   { e.node().Call("appendChild", child.node()) }
func (e *Element) Remove()                 { e.node().Call("remove") }

// Attr returns the attribute, or "" when it is not set.
func (e *Element) Attr(name string) string {
	v := e.node().Call("getAttribute", name)
	if v.IsNull() {
		return ""
	}
	return v.String()
}

// On calls fn, in a new goroutine, every time the event happens on the element.
func (e *Element) On(event string, fn func()) {
	e.node().Call("addEventListener", event, js.FuncOf(func(_ js.Value, args []js.Value) any {
		if event == "submit" && len(args) > 0 {
			args[0].Call("preventDefault")
		}
		run(fn)
		return nil
	}))
}

// Log writes to the web console.
func Log(args ...any) { js.Global().Get("console").Call("log", fmt.Sprint(args...)) }

// After calls fn once, after d.
func After(d time.Duration, fn func()) {
	time.AfterFunc(d, func() { run(fn) })
}

// Fetch gets url and calls fn with the body, or with an error.
func Fetch(url string, fn func(body string, err error)) {
	var ok, text, fail js.Func
	done := func(body string, err error) {
		ok.Release()
		text.Release()
		fail.Release()
		run(func() { fn(body, err) })
	}
	status := 0
	ok = js.FuncOf(func(_ js.Value, args []js.Value) any {
		status = args[0].Get("status").Int()
		args[0].Call("text").Call("then", text, fail)
		return nil
	})
	text = js.FuncOf(func(_ js.Value, args []js.Value) any {
		if status < 200 || status > 299 {
			done(args[0].String(), errors.New("HTTP "+strconv.Itoa(status)))
		} else {
			done(args[0].String(), nil)
		}
		return nil
	})
	fail = js.FuncOf(func(_ js.Value, args []js.Value) any {
		done("", errors.New(args[0].Call("toString").String()))
		return nil
	})
	js.Global().Call("fetch", url).Call("then", ok, fail)
}

var domSymbols = map[string]reflect.Value{
	"Element": reflect.ValueOf((*Element)(nil)),
	"Get":     reflect.ValueOf(Get),
	"All":     reflect.ValueOf(All),
	"Create":  reflect.ValueOf(Create),
	"Log":     reflect.ValueOf(Log),
	"After":   reflect.ValueOf(After),
	"Fetch":   reflect.ValueOf(Fetch),
}
