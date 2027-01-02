// What pages find when their scripts start: the document as objects, events, timers and requests. All of it stands on the
// few functions in $, which Script.cpp provides. Nodes are known by their numbers there and wrapped here.
R"JS((function ($) {
'use strict';
const G = globalThis;
const hidden = (target, values) => { for (const key of Object.keys(values)) Object.defineProperty(target, key, { value: values[key], writable: true, configurable: true }); };
const own = Symbol('own');

// ---- Events ----

class Event {
  constructor(type, init = {}) {
    this.type = String(type);
    this.bubbles = !!init.bubbles;
    this.cancelable = !!init.cancelable;
    this.composed = !!init.composed;
    this.detail = init.detail === undefined ? null : init.detail;
    this.target = this.currentTarget = null;
    this.eventPhase = 0;
    this.defaultPrevented = false;
    this.isTrusted = false;
    this.timeStamp = $.now();
    for (const key in init) if (!(key in this)) this[key] = init[key];
    hidden(this, { stopped: false, ended: false });
  }
  get srcElement() { return this.target; }
  get returnValue() { return !this.defaultPrevented; }
  set returnValue(value) { if (!value) this.preventDefault(); }
  get cancelBubble() { return this.stopped; }
  set cancelBubble(value) { if (value) this.stopped = true; }
  preventDefault() { if (this.cancelable) this.defaultPrevented = true; }
  stopPropagation() { this.stopped = true; }
  stopImmediatePropagation() { this.stopped = this.ended = true; }
  composedPath() { return pathOf(this.target); }
  initEvent(type, bubbles, cancelable) { this.type = type; this.bubbles = !!bubbles; this.cancelable = !!cancelable; }
  initCustomEvent(type, bubbles, cancelable, detail) { this.initEvent(type, bubbles, cancelable); this.detail = detail; }
}
class CustomEvent extends Event {}
class UIEvent extends Event {}
class MouseEvent extends UIEvent {}
class PointerEvent extends MouseEvent {}
class KeyboardEvent extends UIEvent {}
class FocusEvent extends UIEvent {}
class InputEvent extends UIEvent {}
class ProgressEvent extends Event {}
class MessageEvent extends Event {}

const listeners = new WeakMap();
const report = error => { $.log('error', error && error.stack ? String(error) + '\n' + error.stack : String(error)); };
const pathOf = target => {
  const path = [];
  for (let node = target; node; node = node.parentNode) path.push(node);
  if (path.length && path[path.length - 1] === document) path.push(G);
  return path;
};
const handlerOf = (target, type) => {
  const name = 'on' + type;
  const set = target[own] && target[own][name];
  if (set !== undefined) return set;
  if (!(target instanceof Element) || !target.hasAttribute(name)) return null;
  try {
    const made = new Function('event', target.getAttribute(name));
    (target[own] || (target[own] = {}))[name] = made;
    return made;
  } catch (error) {
    report(error);
    return null;
  }
};
const call = (target, event, capturing) => {
  event.currentTarget = target;
  const known = listeners.get(target);
  const list = known && known.get(event.type);
  if (!capturing) {
    const handler = handlerOf(target, event.type);
    if (typeof handler === 'function') {
      try {
        if (handler.call(target, event) === false) event.preventDefault();
      } catch (error) { report(error); }
    }
  }
  if (!list) return;
  for (const item of list.slice()) {
    if (event.ended) return;
    if (item.capture !== capturing) continue;
    if (item.once) target.removeEventListener(event.type, item.listener, item.capture);
    try {
      typeof item.listener === 'function' ? item.listener.call(target, event) : item.listener.handleEvent(event);
    } catch (error) { report(error); }
  }
};
class EventTarget {
  addEventListener(type, listener, options) {
    if (!listener) return;
    const capture = typeof options === 'boolean' ? options : !!(options && options.capture);
    let known = listeners.get(this || G);
    if (!known) listeners.set(this || G, known = new Map());
    let list = known.get(type);
    if (!list) known.set(type, list = []);
    if (list.some(item => item.listener === listener && item.capture === capture)) return;
    list.push({ listener, capture, once: !!(options && options.once) });
    $.listens(String(type));
    if (options && options.signal) options.signal.addEventListener('abort', () => this.removeEventListener(type, listener, capture));
  }
  removeEventListener(type, listener, options) {
    const capture = typeof options === 'boolean' ? options : !!(options && options.capture);
    const known = listeners.get(this || G), list = known && known.get(type);
    if (list) known.set(type, list.filter(item => item.listener !== listener || item.capture !== capture));
  }
  dispatchEvent(event) {
    event.target = this || G;
    const path = this instanceof Node ? pathOf(this) : [this || G];
    event.eventPhase = 1;
    for (let index = path.length - 1; index >= 0 && !event.stopped; --index) call(path[index], event, true);
    event.eventPhase = 2;
    for (let index = 0; index < path.length && !event.stopped && (index === 0 || event.bubbles); ++index) call(path[index], event, false);
    event.eventPhase = 0;
    event.currentTarget = null;
    return !event.defaultPrevented;
  }
}
const withHandlers = (prototype, names) => {
  for (const type of names) {
    const name = 'on' + type;
    Object.defineProperty(prototype, name, {
      configurable: true, enumerable: true,
      get() { return handlerOf(this, type); },
      set(value) { (this[own] || (this[own] = {}))[name] = typeof value === 'function' ? value : null; if (value) $.listens(type); },
    });
  }
};

// ---- Nodes ----

const nodes = new Map();
const byTag = {};
const wrap = id => {
  if (!id) return null;
  let node = nodes.get(id);
  if (node) return node;
  const kind = $.kind(id);
  const type = kind === 2 ? Text : kind === 3 ? DocumentFragment : byTag[$.name(id)] || HTMLElement;
  node = Object.create(type.prototype);
  hidden(node, { id_: id });
  nodes.set(id, node);
  return node;
};
class NodeList extends Array {
  item(index) { return this[index] || null; }
  namedItem(name) { return this.find(node => node.id === name || node.getAttribute('name') === name) || null; }
  static get [Symbol.species]() { return Array; }
}
const listOf = ids => { const list = new NodeList(); for (const id of ids) list.push(wrap(id)); return list; };
const idOf = node => node.id_;
let observers = [], isTelling = false;
const changed = (target, type, details) => {
  if (!observers.length) return;
  for (const observer of observers) {
    if (!observer.targets.some(item => (item.node === target || item.options.subtree && item.node.contains(target)) && (type === 'childList' ? item.options.childList : type === 'attributes' ? item.options.attributes || item.options.attributeFilter && item.options.attributeFilter.includes(details.attributeName) : item.options.characterData))) continue;
    observer.records.push(Object.assign({ type, target, addedNodes: [], removedNodes: [], attributeName: null, oldValue: null, previousSibling: null, nextSibling: null }, details));
    if (isTelling) continue;
    isTelling = true;
    queueMicrotask(() => {
      isTelling = false;
      for (const waiting of observers) {
        const records = waiting.takeRecords();
        if (records.length) try { waiting.callback(records, waiting); } catch (error) { report(error); }
      }
    });
  }
};

class Node extends EventTarget {
  get nodeType() { return $.kind(idOf(this)) === 2 ? (this[own] && this[own].isComment ? 8 : 3) : $.kind(idOf(this)) === 3 ? 11 : 1; }
  get parentNode() { return idOf(this) === $.root() ? document : wrap($.rel(idOf(this), 0)); }
  get parentElement() { const parent = this.parentNode; return parent instanceof Element ? parent : null; }
  get firstChild() { return wrap($.rel(idOf(this), 1)); }
  get lastChild() { return wrap($.rel(idOf(this), 2)); }
  get nextSibling() { return wrap($.rel(idOf(this), 3)); }
  get previousSibling() { return wrap($.rel(idOf(this), 4)); }
  get childNodes() { const list = new NodeList(); for (let id = $.rel(idOf(this), 1); id; id = $.rel(id, 3)) list.push(wrap(id)); return list; }
  hasChildNodes() { return !!$.rel(idOf(this), 1); }
  get ownerDocument() { return document; }
  get isConnected() { return $.contains($.root(), idOf(this)); }
  getRootNode() { let node = this; while (node.parentNode) node = node.parentNode; return node; }
  get textContent() { return $.textOf(idOf(this)); }
  set textContent(value) {
    if (this instanceof Text) { this.data = value; return; }
    const removed = observers.length ? [...this.childNodes] : [];
    $.clear(idOf(this));
    const text = value == null ? '' : String(value);
    if (text) $.insert(idOf(this), $.text(text), 0);
    changed(this, 'childList', { removedNodes: removed, addedNodes: observers.length ? [...this.childNodes] : [] });
  }
  insertBefore(child, before) {
    if (!(child instanceof Node)) throw new TypeError('Not a node');
    if (child.contains(this)) throw new DOMException('A node cannot be put into itself', 'HierarchyRequestError');
    const parts = child instanceof DocumentFragment ? [...child.childNodes] : [child];
    for (const part of parts) $.insert(idOf(this), idOf(part), before ? idOf(before) : 0);
    if (observers.length) changed(this, 'childList', { addedNodes: parts });
    for (const part of parts) if (part instanceof Element) arrived(part);
    return child;
  }
  appendChild(child) { return this.insertBefore(child, null); }
  removeChild(child) {
    if (!child || child.parentNode !== this) throw new DOMException('Not a child of this node', 'NotFoundError');
    $.remove(idOf(child));
    changed(this, 'childList', { removedNodes: [child] });
    return child;
  }
  replaceChild(fresh, old) { this.insertBefore(fresh, old); return this.removeChild(old); }
  remove() { const parent = this.parentNode; if (parent) parent.removeChild(this); }
  contains(other) { return !!other && (other === this || other instanceof Node && idOf(other) !== undefined && $.contains(idOf(this), idOf(other))); }
  compareDocumentPosition(other) { return this === other ? 0 : this.contains(other) ? 20 : other.contains(this) ? 10 : $.before(idOf(this), idOf(other)) ? 4 : 2; }
  isSameNode(other) { return this === other; }
  isEqualNode(other) { return this === other || !!other && this.nodeType === other.nodeType && $.html(idOf(this), true) === $.html(idOf(other), true); }
  normalize() {}
  cloneNode(deep) { return wrap($.clone(idOf(this), !!deep)); }
  before(...items) { const parent = this.parentNode; if (parent) for (const item of items) parent.insertBefore(nodeFrom(item), this); }
  after(...items) { const parent = this.parentNode, next = this.nextSibling; if (parent) for (const item of items) parent.insertBefore(nodeFrom(item), next); }
  replaceWith(...items) { const parent = this.parentNode; this.before(...items); if (parent && this.parentNode === parent) parent.removeChild(this); }
}
Object.assign(Node, { ELEMENT_NODE: 1, TEXT_NODE: 3, COMMENT_NODE: 8, DOCUMENT_NODE: 9, DOCUMENT_FRAGMENT_NODE: 11 });
Object.assign(Node.prototype, { ELEMENT_NODE: 1, TEXT_NODE: 3, COMMENT_NODE: 8, DOCUMENT_NODE: 9, DOCUMENT_FRAGMENT_NODE: 11, namespaceURI: 'http://www.w3.org/1999/xhtml' });
const nodeFrom = item => item instanceof Node ? item : document.createTextNode(String(item));

class CharacterData extends Node {
  get data() { return $.textOf(idOf(this)); }
  set data(value) { $.setData(idOf(this), value == null ? '' : String(value)); changed(this, 'characterData', {}); }
  get nodeValue() { return this.data; }
  set nodeValue(value) { this.data = value; }
  get length() { return this.data.length; }
  get nodeName() { return this.nodeType === 8 ? '#comment' : '#text'; }
  appendData(text) { this.data += text; }
  splitText(offset) { const rest = document.createTextNode(this.data.slice(offset)); this.data = this.data.slice(0, offset); this.after(rest); return rest; }
}
class Text extends CharacterData { get wholeText() { return this.data; } }
class Comment extends Text {}

// What elements, fragments and the document have in common.
const parents = {
  get children() { return this.childNodes.filter(node => node instanceof Element); },
  get childElementCount() { return this.children.length; },
  get firstElementChild() { let node = this.firstChild; while (node && !(node instanceof Element)) node = node.nextSibling; return node; },
  get lastElementChild() { let node = this.lastChild; while (node && !(node instanceof Element)) node = node.previousSibling; return node; },
  querySelector(selector) { const found = $.query(idOf(this) || 0, String(selector), 1); return found.length ? wrap(found[0]) : null; },
  querySelectorAll(selector) { return listOf($.query(idOf(this) || 0, String(selector), 0)); },
  getElementsByTagName(name) { return name === '*' ? listOf($.query(idOf(this) || 0, '*', 0)) : listOf($.named(idOf(this) || 0, String(name).toLowerCase())); },
  getElementsByClassName(names) { return this.querySelectorAll(String(names).trim().split(/\s+/).map(name => '.' + CSS.escape(name)).join('')); },
  append(...items) { for (const item of items) this.appendChild(nodeFrom(item)); },
  prepend(...items) { const first = this.firstChild; for (const item of items) this.insertBefore(nodeFrom(item), first); },
  replaceChildren(...items) { this.textContent = ''; this.append(...items); },
};
const mixIn = (type, source) => Object.defineProperties(type.prototype, Object.getOwnPropertyDescriptors(source));

class DocumentFragment extends Node {
  constructor() { super(); return wrap($.create('#fragment')); }
  get nodeName() { return '#document-fragment'; }
  getElementById(id) { return this.querySelector('#' + CSS.escape(id)); }
}
mixIn(DocumentFragment, parents);

const toHyphens = name => name === 'cssFloat' ? 'float' : name.replace(/[A-Z]/g, letter => '-' + letter.toLowerCase());
const readStyle = text => {
  const found = new Map();
  for (const part of text.split(/;(?![^(]*\))/)) { const colon = part.indexOf(':'); if (colon > 0) found.set(part.slice(0, colon).trim().toLowerCase(), part.slice(colon + 1).trim()); }
  return found;
};
const styleOf = element => {
  const write = map => element.setAttribute('style', [...map].map(([name, value]) => name + ': ' + value).join('; '));
  const read = () => readStyle(element.getAttribute('style') || '');
  const tools = {
    getPropertyValue: name => (read().get(name) || '').replace(/\s*!important$/, ''),
    getPropertyPriority: name => /!important$/.test(read().get(name) || '') ? 'important' : '',
    setProperty(name, value, priority) { const map = read(); value === '' || value == null ? map.delete(name) : map.set(name, value + (priority ? ' !important' : '')); write(map); },
    removeProperty(name) { const map = read(), old = map.get(name) || ''; map.delete(name); write(map); return old; },
    item: index => [...read().keys()][index] || '',
  };
  return new Proxy(tools, {
    get: (target, name) => typeof name !== 'string' ? undefined : name === 'cssText' ? element.getAttribute('style') || '' : name === 'length' ? read().size : target[name] || tools.getPropertyValue(toHyphens(name)),
    set: (target, name, value) => { name === 'cssText' ? element.setAttribute('style', value) : tools.setProperty(toHyphens(name), value == null ? '' : String(value)); return true; },
    has: () => true,
  });
};
class DOMTokenList {
  constructor(element, name) { hidden(this, { element, name }); }
  get words() { const text = this.element.getAttribute(this.name); return text ? text.trim().split(/\s+/).filter(Boolean) : []; }
  get length() { return this.words.length; }
  get value() { return this.element.getAttribute(this.name) || ''; }
  set value(text) { this.element.setAttribute(this.name, text); }
  item(index) { return this.words[index] || null; }
  contains(word) { return this.words.includes(String(word)); }
  add(...more) { const words = this.words, before = words.length; for (const word of more) if (!words.includes(String(word))) words.push(String(word)); if (words.length !== before) this.value = words.join(' '); }
  remove(...less) { const words = this.words, left = words.filter(word => !less.map(String).includes(word)); if (left.length !== words.length) this.value = left.join(' '); }
  toggle(word, force) { const wanted = force === undefined ? !this.contains(word) : !!force; wanted ? this.add(word) : this.remove(word); return wanted; }
  replace(old, fresh) { if (!this.contains(old)) return false; this.value = this.words.map(word => word === old ? fresh : word).join(' '); return true; }
  supports() { return true; }
  forEach(action, self) { this.words.forEach(action, self); }
  toString() { return this.value; }
  [Symbol.iterator]() { return this.words[Symbol.iterator](); }
}
class DOMRect {
  constructor(x = 0, y = 0, width = 0, height = 0) { Object.assign(this, { x, y, width, height, left: x, top: y, right: x + width, bottom: y + height }); }
  toJSON() { return { ...this }; }
}

class Element extends Node {
  constructor() { super(); return wrap($.create('div')); }
  get tagName() { return $.name(idOf(this)).toUpperCase(); }
  get localName() { return $.name(idOf(this)); }
  get nodeName() { return this.tagName; }
  get nodeValue() { return null; }
  set nodeValue(value) {}
  getAttribute(name) { return $.attr(idOf(this), String(name).toLowerCase()); }
  hasAttribute(name) { return this.getAttribute(name) !== null; }
  setAttribute(name, value) {
    name = String(name).toLowerCase();
    value = String(value);
    const oldValue = observers.length ? this.getAttribute(name) : null;
    $.setAttr(idOf(this), name, value);
    if (this[own] && name.startsWith('on')) delete this[own][name];
    if (name.startsWith('on')) $.listens(name.slice(2));
    changed(this, 'attributes', { attributeName: name, oldValue });
    if (name === 'src' && value) loading(this);
  }
  removeAttribute(name) { name = String(name).toLowerCase(); if (!this.hasAttribute(name)) return; $.setAttr(idOf(this), name, null); changed(this, 'attributes', { attributeName: name }); }
  toggleAttribute(name, force) { const wanted = force === undefined ? !this.hasAttribute(name) : !!force; wanted ? this.hasAttribute(name) || this.setAttribute(name, '') : this.removeAttribute(name); return wanted; }
  getAttributeNS(space, name) { return this.getAttribute(name); }
  setAttributeNS(space, name, value) { this.setAttribute(name, value); }
  hasAttributeNS(space, name) { return this.hasAttribute(name); }
  removeAttributeNS(space, name) { this.removeAttribute(name); }
  getAttributeNames() { return $.attrs(idOf(this)); }
  hasAttributes() { return this.getAttributeNames().length > 0; }
  get attributes() {
    const list = this.getAttributeNames().map(name => ({ name, localName: name, value: this.getAttribute(name), specified: true }));
    for (const item of [...list]) if (!(item.name in list)) list[item.name] = item;
    list.getNamedItem = name => list.find(item => item.name === name) || null;
    return list;
  }
  getAttributeNode(name) { return this.attributes.getNamedItem(name); }
  get id() { return this.getAttribute('id') || ''; }
  set id(value) { this.setAttribute('id', value); }
  get className() { return this.getAttribute('class') || ''; }
  set className(value) { this.setAttribute('class', value); }
  get classList() { return new DOMTokenList(this, 'class'); }
  set classList(value) { this.className = value; }
  get relList() { return new DOMTokenList(this, 'rel'); }
  get part() { return new DOMTokenList(this, 'part'); }
  get style() { const mine = this[own] || (this[own] = {}); return mine.style || (mine.style = styleOf(this)); }
  set style(value) { this.setAttribute('style', value); }
  get dataset() {
    const element = this, nameOf = name => 'data-' + toHyphens(name);
    return new Proxy({}, {
      get: (target, name) => { if (typeof name !== 'string') return undefined; const value = element.getAttribute(nameOf(name)); return value === null ? undefined : value; },
      set: (target, name, value) => { element.setAttribute(nameOf(name), value); return true; },
      has: (target, name) => element.hasAttribute(nameOf(name)),
      deleteProperty: (target, name) => { element.removeAttribute(nameOf(name)); return true; },
      ownKeys: () => element.getAttributeNames().filter(name => name.startsWith('data-')).map(name => name.slice(5).replace(/-([a-z])/g, (all, letter) => letter.toUpperCase())),
      getOwnPropertyDescriptor: (target, name) => { const value = element.getAttribute(nameOf(name)); return value === null ? undefined : { value, writable: true, enumerable: true, configurable: true }; },
    });
  }
  get innerHTML() { return $.html(idOf(this), false); }
  set innerHTML(value) {
    const removed = observers.length ? [...this.childNodes] : [];
    $.setHtml(idOf(this), value == null ? '' : String(value));
    if (observers.length) changed(this, 'childList', { removedNodes: removed, addedNodes: [...this.childNodes] });
  }
  get outerHTML() { return $.html(idOf(this), true); }
  set outerHTML(value) { this.insertAdjacentHTML('beforebegin', value); this.remove(); }
  get innerText() { return $.textOf(idOf(this)); }
  set innerText(value) { this.textContent = value; }
  get outerText() { return this.innerText; }
  insertAdjacentHTML(place, html) { const holder = document.createDocumentFragment(); $.setHtml(idOf(holder), String(html)); this.insertAdjacentElement(place, holder); }
  insertAdjacentText(place, text) { this.insertAdjacentElement(place, document.createTextNode(text)); }
  insertAdjacentElement(place, node) {
    place = String(place).toLowerCase();
    if (place === 'beforebegin') this.before(node);
    else if (place === 'afterbegin') this.insertBefore(node, this.firstChild);
    else if (place === 'beforeend') this.appendChild(node);
    else if (place === 'afterend') this.after(node);
    else throw new SyntaxError('Unknown place');
    return node;
  }
  get nextElementSibling() { let node = this.nextSibling; while (node && !(node instanceof Element)) node = node.nextSibling; return node; }
  get previousElementSibling() { let node = this.previousSibling; while (node && !(node instanceof Element)) node = node.previousSibling; return node; }
  matches(selector) { return $.matches(idOf(this), String(selector)); }
  webkitMatchesSelector(selector) { return this.matches(selector); }
  closest(selector) { const found = $.closest(idOf(this), String(selector)); return found ? wrap(found) : null; }
  getBoundingClientRect() { const box = $.box(idOf(this)); return box ? new DOMRect(box[0], box[1], box[2], box[3]) : new DOMRect(); }
  getClientRects() { const box = this.getBoundingClientRect(); return box.width || box.height ? [box] : []; }
  get clientWidth() { return this === document.documentElement || this === document.body ? $.width() : Math.round(this.getBoundingClientRect().width); }
  get clientHeight() { return this === document.documentElement ? $.height() : Math.round(this.getBoundingClientRect().height); }
  get scrollWidth() { return this.clientWidth; }
  get scrollHeight() { return this === document.documentElement || this === document.body ? $.pageHeight() : this.clientHeight; }
  get scrollTop() { return this === document.documentElement || this === document.body ? $.scrollY() : 0; }
  set scrollTop(value) { if (this === document.documentElement || this === document.body) $.scrollTo(+value || 0); }
  get scrollLeft() { return 0; }
  set scrollLeft(value) {}
  get clientTop() { return 0; }
  get clientLeft() { return 0; }
  scrollIntoView() { $.scrollTo($.scrollY() + this.getBoundingClientRect().top); }
  scroll() {}
  scrollTo() {}
  scrollBy() {}
  animate() { const done = Promise.resolve(); return { finished: done, cancel() {}, finish() {}, play() {}, pause() {}, addEventListener() {}, onfinish: null }; }
  getAnimations() { return []; }
  attachShadow() { return this; }
  get shadowRoot() { return null; }
  requestFullscreen() { return Promise.reject(new TypeError('Not available')); }
  setPointerCapture() {}
  releasePointerCapture() {}
  get baseURI() { return document.baseURI; }
}
mixIn(Element, parents);

class HTMLElement extends Element {
  get offsetParent() { return $.box(idOf(this)) ? document.body : null; }
  get offsetWidth() { return this.clientWidth; }
  get offsetHeight() { return this.clientHeight; }
  get offsetTop() { return Math.round(this.getBoundingClientRect().top + $.scrollY()); }
  get offsetLeft() { return Math.round(this.getBoundingClientRect().left); }
  click() { const event = new MouseEvent('click', { bubbles: true, cancelable: true, button: 0 }); if (this.dispatchEvent(event)) $.click(idOf(this)); }
  focus() { active = this; }
  blur() { active = null; }
}
withHandlers(HTMLElement.prototype, ['click', 'dblclick', 'mousedown', 'mouseup', 'mouseover', 'mouseout', 'mouseenter', 'mouseleave', 'mousemove', 'touchstart', 'touchend', 'touchmove', 'pointerdown', 'pointerup', 'keydown', 'keyup', 'keypress', 'input', 'change',
  'submit', 'reset', 'focus', 'blur', 'load', 'error', 'scroll', 'toggle', 'transitionend', 'animationend', 'select', 'contextmenu', 'invalid']);

// Properties that are attributes under another name.
const reflect = (type, kind, names) => {
  for (const name of names) {
    const [property, attribute = property.toLowerCase()] = name.split(':');
    Object.defineProperty(type.prototype, property, {
      configurable: true, enumerable: true,
      get() {
        const value = this.getAttribute(attribute);
        if (kind === 'flag') return value !== null;
        if (kind === 'number') return parseInt(value, 10) || 0;
        if (kind === 'address') return value === null ? '' : $.resolve(value) || value;
        return value === null ? '' : value;
      },
      set(value) { kind === 'flag' ? this.toggleAttribute(attribute, !!value) : this.setAttribute(attribute, value); },
    });
  }
};
reflect(HTMLElement, 'text', ['title', 'lang', 'dir', 'name', 'type', 'rel', 'target', 'media', 'content', 'htmlFor:for', 'accessKey', 'role', 'align', 'slot', 'contentEditable']);
reflect(HTMLElement, 'flag', ['hidden', 'autofocus', 'draggable', 'inert']);
reflect(HTMLElement, 'number', ['tabIndex']);
const element = (tags, base = HTMLElement, body = {}) => {
  const type = class extends base { constructor() { super(); return document.createElement(tags.split(' ')[0]); } };
  Object.defineProperties(type.prototype, Object.getOwnPropertyDescriptors(body));
  for (const tag of tags.split(' ')) byTag[tag] = type;
  return type;
};
const addressParts = {};
for (const part of ['protocol', 'host', 'hostname', 'port', 'pathname', 'search', 'hash', 'origin']) Object.defineProperty(addressParts, part, { configurable: true, enumerable: true, get() { const parts = $.parts(this.href); return parts ? parts[part] : ''; } });
const HTMLAnchorElement = element('a area', HTMLElement, addressParts);
reflect(HTMLAnchorElement, 'address', ['href']);
reflect(HTMLAnchorElement, 'text', ['download', 'hreflang']);
Object.defineProperty(HTMLAnchorElement.prototype, 'text', { get() { return this.textContent; }, set(value) { this.textContent = value; } });
HTMLAnchorElement.prototype.toString = function () { return this.href; };
const HTMLImageElement = element('img', HTMLElement, {
  get complete() { return true; },
  get naturalWidth() { const size = $.picture(idOf(this)); return size ? size[0] : 0; },
  get naturalHeight() { const size = $.picture(idOf(this)); return size ? size[1] : 0; },
  get currentSrc() { return this.src; },
  decode() { return Promise.resolve(); },
});
reflect(HTMLImageElement, 'address', ['src']);
reflect(HTMLImageElement, 'text', ['alt', 'srcset', 'sizes', 'loading', 'decoding', 'crossOrigin', 'referrerPolicy']);
reflect(HTMLImageElement, 'number', ['width', 'height']);
const HTMLScriptElement = element('script', HTMLElement, { get text() { return this.textContent; }, set text(value) { this.textContent = value; } });
reflect(HTMLScriptElement, 'address', ['src']);
reflect(HTMLScriptElement, 'flag', ['async', 'defer', 'noModule']);
reflect(HTMLScriptElement, 'text', ['charset', 'crossOrigin', 'integrity']);
const HTMLLinkElement = element('link', HTMLElement, { get sheet() { return null; } });
reflect(HTMLLinkElement, 'address', ['href']);
const HTMLStyleElement = element('style', HTMLElement, { get sheet() { const style = this; return { cssRules: [], insertRule(rule) { style.appendChild(document.createTextNode(rule)); return 0; }, deleteRule() {} }; } });
const HTMLIFrameElement = element('iframe', HTMLElement, { get contentWindow() { return null; }, get contentDocument() { return null; } });
reflect(HTMLIFrameElement, 'address', ['src']);
const HTMLTemplateElement = element('template', HTMLElement, {
  get content() { const mine = this[own] || (this[own] = {}); if (!mine.content) { mine.content = document.createDocumentFragment(); for (const child of [...this.childNodes]) mine.content.appendChild(child); } return mine.content; },
});
const controls = {
  get value() { return $.value(idOf(this)); },
  set value(value) { $.setValue(idOf(this), value == null ? '' : String(value)); },
  get form() { const id = $.form(idOf(this)); return id ? wrap(id) : null; },
  get labels() { return this.id ? document.querySelectorAll('label[for="' + this.id + '"]') : []; },
  get validity() { return { valid: true }; },
  checkValidity() { return true; }, reportValidity() { return true; }, setCustomValidity() {}, select() {}, setSelectionRange() {},
};
const HTMLInputElement = element('input', HTMLElement, controls);
Object.defineProperties(HTMLInputElement.prototype, {
  checked: { configurable: true, get() { return $.checked(idOf(this)); }, set(value) { $.setChecked(idOf(this), !!value); } },
  type: { configurable: true, get() { return (this.getAttribute('type') || 'text').toLowerCase(); }, set(value) { this.setAttribute('type', value); } },
  valueAsNumber: { configurable: true, get() { return parseFloat(this.value); }, set(value) { this.value = value; } },
  files: { value: null },
});
reflect(HTMLInputElement, 'text', ['placeholder', 'min', 'max', 'step', 'pattern', 'autocomplete', 'accept', 'alt', 'defaultValue:value', 'inputMode']);
reflect(HTMLInputElement, 'flag', ['disabled', 'required', 'readOnly', 'multiple', 'defaultChecked:checked']);
reflect(HTMLInputElement, 'number', ['maxLength', 'size']);
const HTMLTextAreaElement = element('textarea', HTMLElement, controls);
reflect(HTMLTextAreaElement, 'text', ['placeholder']);
reflect(HTMLTextAreaElement, 'flag', ['disabled', 'required', 'readOnly']);
const HTMLButtonElement = element('button', HTMLElement, { get form() { const id = $.form(idOf(this)); return id ? wrap(id) : null; } });
reflect(HTMLButtonElement, 'text', ['value']);
reflect(HTMLButtonElement, 'flag', ['disabled']);
const HTMLSelectElement = element('select', HTMLElement, controls);
Object.defineProperties(HTMLSelectElement.prototype, {
  options: { get() { return this.querySelectorAll('option'); } },
  length: { get() { return this.options.length; } },
  selectedIndex: { get() { return this.options.findIndex(option => option.value === this.value); }, set(index) { const option = this.options[index]; this.value = option ? option.value : ''; } },
  selectedOptions: { get() { return this.options.filter(option => option.value === this.value); } },
});
HTMLSelectElement.prototype.add = function (option, before) { this.insertBefore(option, before || null); };
reflect(HTMLSelectElement, 'flag', ['disabled', 'multiple', 'required']);
const HTMLOptionElement = element('option', HTMLElement, {
  get value() { const value = this.getAttribute('value'); return value === null ? this.text : value; }, set value(value) { this.setAttribute('value', value); },
  get text() { return this.textContent.trim(); }, set text(value) { this.textContent = value; },
  get index() { const select = this.closest('select'); return select ? select.options.indexOf(this) : 0; },
});
reflect(HTMLOptionElement, 'flag', ['selected', 'disabled', 'defaultSelected:selected']);
const HTMLFormElement = element('form', HTMLElement, {
  get elements() { return listOf($.fields(idOf(this))); },
  get length() { return this.elements.length; },
  submit() { $.submit(idOf(this), 0); },
  requestSubmit(button) { if (this.dispatchEvent(new Event('submit', { bubbles: true, cancelable: true }))) $.submit(idOf(this), button ? idOf(button) : 0); },
  reset() { $.reset(idOf(this)); },
  checkValidity() { return true; }, reportValidity() { return true; },
});
reflect(HTMLFormElement, 'text', ['method', 'enctype', 'acceptCharset:accept-charset']);
reflect(HTMLFormElement, 'address', ['action']);
const HTMLDetailsElement = element('details'), HTMLDialogElement = element('dialog', HTMLElement, { show() { this.open = true; }, showModal() { this.open = true; }, close() { this.open = false; } });
reflect(HTMLDetailsElement, 'flag', ['open']);
reflect(HTMLDialogElement, 'flag', ['open']);
const media = { play() { return Promise.reject(new DOMException('Not available', 'NotSupportedError')); }, pause() {}, load() {}, canPlayType() { return ''; }, get paused() { return true; }, get duration() { return NaN; }, currentTime: 0, volume: 1, muted: true };
const HTMLMediaElement = element('audio video', HTMLElement, media);
reflect(HTMLMediaElement, 'address', ['src', 'poster']);
const HTMLCanvasElement = element('canvas', HTMLElement, { getContext() { return null; }, toDataURL() { return 'data:,'; } });
reflect(HTMLCanvasElement, 'number', ['width', 'height']);
const HTMLTableElement = element('table', HTMLElement, { get rows() { return this.querySelectorAll('tr'); }, get tBodies() { return this.querySelectorAll('tbody'); }, insertRow() { return this.appendChild(document.createElement('tr')); } });
const HTMLTableRowElement = element('tr', HTMLElement, { get cells() { return this.children; }, get rowIndex() { const table = this.closest('table'); return table ? table.rows.indexOf(this) : -1; }, insertCell() { return this.appendChild(document.createElement('td')); } });
const HTMLTableCellElement = element('td th', HTMLElement, { get cellIndex() { return [...this.parentNode.children].indexOf(this); } });
reflect(HTMLTableCellElement, 'number', ['colSpan', 'rowSpan']);
const plain = { HTMLDivElement: 'div', HTMLSpanElement: 'span', HTMLParagraphElement: 'p', HTMLUListElement: 'ul', HTMLOListElement: 'ol', HTMLLIElement: 'li', HTMLBodyElement: 'body', HTMLHeadElement: 'head', HTMLHtmlElement: 'html', HTMLMetaElement: 'meta', HTMLLabelElement: 'label',
  HTMLHeadingElement: 'h1 h2 h3 h4 h5 h6', HTMLSourceElement: 'source', HTMLPictureElement: 'picture', HTMLPreElement: 'pre', SVGElement: 'svg' };
for (const name in plain) G[name] = element(plain[name]);
reflect(byTag.meta, 'text', ['httpEquiv:http-equiv']);

// Scripts, styles and pictures that a script puts into the page.
const arrived = part => {
  if (!part.isConnected) return;
  const every = part.localName === 'script' || part.localName === 'link' || part.localName === 'style' ? [part] : part.childElementCount ? part.querySelectorAll('script,link') : [];
  for (const item of every) {
    const mine = item[own] || (item[own] = {});
    if (mine.hasStarted) continue;
    mine.hasStarted = true;
    if (item.localName === 'script') $.script(idOf(item));
    else if (item.localName === 'link' && /stylesheet/i.test(item.rel)) { $.sheet(idOf(item)); later(() => item.dispatchEvent(new Event('load')), 0); }
  }
};
const loading = item => { if (item.localName === 'img' || item.localName === 'iframe') later(() => item.dispatchEvent(new Event('load')), 0); };

// ---- The document and the window ----

let active = null, state = 'loading', current = null;
class Document extends Node {
  get nodeType() { return 9; }
  get nodeName() { return '#document'; }
  get parentNode() { return null; }
  get firstChild() { return this.documentElement; }
  get lastChild() { return this.documentElement; }
  get childNodes() { return listOf([$.root()]); }
  get ownerDocument() { return null; }
  get isConnected() { return true; }
  get textContent() { return null; }
  contains(node) { return !!node && (node === this || node.isConnected); }
  get documentElement() { return wrap($.root()); }
  get head() { return wrap($.head()); }
  get body() { return wrap($.body()); }
  get title() { const item = this.querySelector('title'); return item ? item.textContent.trim() : ''; }
  set title(value) { let item = this.querySelector('title'); if (!item) this.head.appendChild(item = this.createElement('title')); item.textContent = value; $.title(String(value)); }
  get readyState() { return state; }
  get currentScript() { return current; }
  get activeElement() { return active || this.body; }
  get defaultView() { return G; }
  get cookie() { return $.cookie(); }
  set cookie(value) { $.setCookie(String(value)); }
  get location() { return location; }
  set location(value) { location.href = value; }
  get URL() { return location.href; }
  get documentURI() { return location.href; }
  get baseURI() { return $.resolve('') || location.href; }
  get domain() { return location.hostname; }
  get referrer() { return ''; }
  get forms() { return this.getElementsByTagName('form'); }
  get images() { return this.getElementsByTagName('img'); }
  get links() { return this.querySelectorAll('a[href]'); }
  get scripts() { return this.getElementsByTagName('script'); }
  get styleSheets() { return []; }
  get scrollingElement() { return this.documentElement; }
  get implementation() { return { createHTMLDocument: () => { const body = document.createElement('body'), head = document.createElement('head'); return { body, head, documentElement: body, createElement: name => document.createElement(name), createTextNode: text => document.createTextNode(text), querySelector: selector => body.querySelector(selector), querySelectorAll: selector => body.querySelectorAll(selector) }; }, hasFeature: () => true }; }
  get fonts() { return { ready: Promise.resolve(), load: () => Promise.resolve([]), check: () => true, addEventListener() {} }; }
  getElementById(id) { return wrap($.byId(String(id))); }
  getElementsByName(name) { return this.querySelectorAll('[name="' + name + '"]'); }
  createElement(name) { return wrap($.create(String(name).toLowerCase())); }
  createElementNS(space, name) { return this.createElement(name); }
  createTextNode(text) { return wrap($.text(String(text))); }
  createComment() { const node = wrap($.text('')); node[own] = { isComment: true }; return node; }
  createDocumentFragment() { return wrap($.create('#fragment')); }
  createEvent() { return new CustomEvent(''); }
  createRange() { return { selectNodeContents() {}, setStart() {}, setEnd() {}, collapse() {}, getBoundingClientRect: () => new DOMRect(), createContextualFragment(html) { const holder = document.createDocumentFragment(); $.setHtml(idOf(holder), html); return holder; } }; }
  createTreeWalker(root, what = -1) {
    const all = []; const visit = node => { for (const child of node.childNodes) { if (what === -1 || what >>> 0 === 4294967295 || (what & 1 && child.nodeType === 1) || (what & 4 && child.nodeType === 3)) all.push(child); visit(child); } };
    visit(root); let at = -1;
    return { root, currentNode: root, nextNode() { const node = all[++at] || null; if (node) this.currentNode = node; return node; } };
  }
  importNode(node, deep) { return node.cloneNode(deep); }
  adoptNode(node) { node.remove(); return node; }
  hasFocus() { return true; }
  execCommand() { return false; }
  elementFromPoint() { return null; }
  getSelection() { return G.getSelection(); }
  write(...texts) {
    const holder = this.createDocumentFragment();
    $.setHtml(idOf(holder), texts.join(''));
    if (current && current.parentNode) current.after(holder); else if (state !== 'loading') $.log('note', 'document.write() after loading was ignored'); else this.body.appendChild(holder);
  }
  writeln(...texts) { this.write(...texts, '\n'); }
  open() { return this; }
  close() {}
}
Object.assign(Document.prototype, { hidden: false, visibilityState: 'visible', compatMode: 'CSS1Compat', characterSet: 'UTF-8', charset: 'UTF-8', contentType: 'text/html', designMode: 'off' });
mixIn(Document, { querySelector: parents.querySelector, querySelectorAll: parents.querySelectorAll, getElementsByTagName: parents.getElementsByTagName, getElementsByClassName: parents.getElementsByClassName });
Object.defineProperty(Document.prototype, 'children', { get() { return listOf([$.root()]); } });
withHandlers(Document.prototype, ['click', 'keydown', 'keyup', 'readystatechange', 'scroll', 'touchstart', 'mousemove', 'visibilitychange']);
const document = Object.create(Document.prototype);
hidden(document, { id_: 0 });

const location = {
  get href() { return $.address(); },
  set href(value) { $.go(String(value), false); },
  assign(value) { $.go(String(value), false); },
  replace(value) { $.go(String(value), true); },
  reload() { $.go('', true); },
  toString() { return $.address(); },
};
for (const part of ['protocol', 'host', 'hostname', 'port', 'pathname', 'search', 'hash', 'origin']) {
  Object.defineProperty(location, part, {
    enumerable: true, get: () => $.parts($.address())[part],
    set: value => { if (part === 'hash') $.go('#' + String(value).replace(/^#/, ''), false); else if (part === 'search') $.go('?' + String(value).replace(/^\?/, ''), false); else if (part === 'pathname') $.go(String(value), false); },
  });
}
let past = null;
const history = { get state() { return past; }, length: 1, scrollRestoration: 'auto', pushState(data, title, address) { past = data; if (address != null) $.rename(String(address)); }, replaceState(data, title, address) { this.pushState(data, title, address); }, back() { $.back(-1); }, forward() { $.back(1); }, go(steps) { steps ? $.back(steps) : location.reload(); } };

const makeStorage = () => {
  const held = new Map();
  const tools = { getItem: key => held.has(String(key)) ? held.get(String(key)) : null, setItem(key, value) { value = String(value); if (value.length > 100000 || held.size > 200) throw new DOMException('Too much', 'QuotaExceededError'); held.set(String(key), value); }, removeItem: key => { held.delete(String(key)); }, clear: () => held.clear(), key: index => [...held.keys()][index] || null };
  return new Proxy(tools, { get: (target, name) => name === 'length' ? held.size : name in target ? target[name] : held.get(name), set: (target, name, value) => { tools.setItem(name, value); return true; }, deleteProperty: (target, name) => { held.delete(name); return true; }, has: (target, name) => held.has(name), ownKeys: () => [...held.keys()], getOwnPropertyDescriptor: (target, name) => held.has(name) ? { value: held.get(name), writable: true, enumerable: true, configurable: true } : undefined });
};

// ---- Timers ----

let timers = [], lastTimer = 0;
const later = (action, wait, every, rest) => { const id = ++lastTimer; timers.push({ id, action, due: $.now() + wait, every, rest }); $.wake(wait); return id; };
const setTimeout = (action, wait, ...rest) => later(action, Math.max(0, +wait || 0), 0, rest);
const setInterval = (action, wait, ...rest) => later(action, Math.max(50, +wait || 0), Math.max(50, +wait || 0), rest);
const clearTimer = id => { timers = timers.filter(timer => timer.id !== id); };
const runTimers = () => {
  const now = $.now(), due = timers.filter(timer => timer.due <= now).sort((first, second) => first.due - second.due || first.id - second.id);
  for (const timer of due) {
    if (!timers.includes(timer)) continue;
    if (timer.every) timer.due = now + timer.every; else timers = timers.filter(other => other !== timer);
    try { typeof timer.action === 'function' ? timer.action.apply(G, timer.rest) : (0, eval)(String(timer.action)); } catch (error) { report(error); }
  }
  return timers.length ? Math.max(1, Math.min(...timers.map(timer => timer.due)) - $.now()) : -1;
};

// ---- Requests ----

class Headers {
  constructor(init) { hidden(this, { held: new Map() }); if (init) for (const [name, value] of init instanceof Headers || Array.isArray(init) ? init : Object.entries(init)) this.append(name, value); }
  append(name, value) { name = String(name).toLowerCase(); this.held.set(name, this.held.has(name) ? this.held.get(name) + ', ' + value : String(value)); }
  set(name, value) { this.held.set(String(name).toLowerCase(), String(value)); }
  get(name) { const value = this.held.get(String(name).toLowerCase()); return value === undefined ? null : value; }
  has(name) { return this.held.has(String(name).toLowerCase()); }
  delete(name) { this.held.delete(String(name).toLowerCase()); }
  forEach(action) { this.held.forEach((value, name) => action(value, name, this)); }
  keys() { return this.held.keys(); }
  values() { return this.held.values(); }
  entries() { return this.held.entries(); }
  [Symbol.iterator]() { return this.held.entries(); }
}
const requests = new Map();
let lastRequest = 0;
const ask = (address, options, whenDone) => {
  const id = ++lastRequest;
  const headers = new Headers(options.headers);
  let body = options.body;
  if (body instanceof URLSearchParams) { body = body.toString(); if (!headers.has('content-type')) headers.set('content-type', 'application/x-www-form-urlencoded;charset=UTF-8'); }
  if (body instanceof FormData) { body = new URLSearchParams([...body]).toString(); headers.set('content-type', 'application/x-www-form-urlencoded;charset=UTF-8'); }
  if (body != null && !headers.has('content-type')) headers.set('content-type', 'text/plain;charset=UTF-8');
  requests.set(id, whenDone);
  $.fetch(id, String(address), String(options.method || 'GET').toUpperCase(), [...headers].map(([name, value]) => name + ': ' + value).join('\n'), body == null ? null : String(body), options.credentials !== 'omit');
  return id;
};
const answer = (id, problem, status, address, type, text) => {
  const whenDone = requests.get(id);
  requests.delete(id);
  if (whenDone) whenDone({ problem, status, address, type, text });
};
class Response {
  constructor(text = '', init = {}) { hidden(this, { text_: text == null ? '' : String(text) }); this.status = init.status === undefined ? 200 : init.status; this.statusText = init.statusText || ''; this.ok = this.status >= 200 && this.status < 300; this.headers = new Headers(init.headers); this.url = init.url || ''; this.type = 'basic'; this.redirected = false; this.bodyUsed = false; this.body = null; }
  text() { this.bodyUsed = true; return Promise.resolve(this.text_); }
  json() { return this.text().then(JSON.parse); }
  arrayBuffer() { return this.text().then(text => new TextEncoder().encode(text).buffer); }
  blob() { return Promise.reject(new TypeError('Not available')); }
  clone() { return new Response(this.text_, this); }
}
class Request { constructor(input, init = {}) { Object.assign(this, { method: 'GET' }, typeof input === 'object' ? input : {}, init); this.url = typeof input === 'string' ? $.resolve(input) || input : input.url || String(input); this.headers = new Headers(this.headers); } }
const fetch = (input, init = {}) => new Promise((resolve, reject) => {
  const wanted = input instanceof Request ? Object.assign({}, input, init) : init, signal = wanted.signal;
  if (signal && signal.aborted) return reject(new DOMException('Aborted', 'AbortError'));
  const id = ask(input instanceof Request ? input.url : input, wanted, result => result.problem ? reject(new TypeError(result.problem)) : resolve(new Response(result.text, { status: result.status, url: result.address, headers: { 'content-type': result.type } })));
  if (signal) signal.addEventListener('abort', () => { requests.delete(id); reject(new DOMException('Aborted', 'AbortError')); });
});
class XMLHttpRequest extends EventTarget {
  constructor() { super(); Object.assign(this, { readyState: 0, status: 0, statusText: '', responseText: '', response: '', responseType: '', responseURL: '', timeout: 0, withCredentials: false, upload: new EventTarget() }); hidden(this, { wanted: null }); }
  open(method, address, isAsync = true) { this.wanted = { method, address, headers: {} }; if (!isAsync) $.log('note', 'A synchronous request was made asynchronous'); this.enter(1); }
  setRequestHeader(name, value) { this.wanted.headers[name] = value; }
  overrideMimeType() {}
  enter(value) { this.readyState = value; this.dispatchEvent(new Event('readystatechange')); }
  send(body) {
    const id = ask(this.wanted.address, { method: this.wanted.method, headers: this.wanted.headers, body }, result => {
      this.status = result.problem ? 0 : result.status;
      this.statusText = this.status === 200 ? 'OK' : '';
      this.responseURL = result.address || '';
      this.responseText = result.problem ? '' : result.text;
      hidden(this, { type: result.type || '' });
      try { this.response = this.responseType === 'json' ? JSON.parse(this.responseText) : this.responseText; } catch (error) { this.response = null; }
      this.enter(4);
      this.dispatchEvent(new ProgressEvent(result.problem ? 'error' : 'load', { loaded: this.responseText.length, total: this.responseText.length, lengthComputable: true }));
      this.dispatchEvent(new ProgressEvent('loadend'));
    });
    hidden(this, { number: id });
  }
  abort() { requests.delete(this.number); }
  getResponseHeader(name) { return /^content-type$/i.test(name) ? this.type || null : null; }
  getAllResponseHeaders() { return this.type ? 'content-type: ' + this.type + '\r\n' : ''; }
}
withHandlers(XMLHttpRequest.prototype, ['readystatechange', 'load', 'error', 'loadend', 'abort', 'timeout', 'progress']);
Object.assign(XMLHttpRequest, { UNSENT: 0, OPENED: 1, HEADERS_RECEIVED: 2, LOADING: 3, DONE: 4 });

class URLSearchParams {
  constructor(init = '') {
    hidden(this, { list: [] });
    if (typeof init === 'string') { for (const part of init.replace(/^\?/, '').split('&')) if (part) { const at = part.indexOf('='), read = text => { try { return decodeURIComponent(text.replace(/\+/g, ' ')); } catch (error) { return text; } }; this.list.push([read(at < 0 ? part : part.slice(0, at)), at < 0 ? '' : read(part.slice(at + 1))]); } }
    else for (const [name, value] of init[Symbol.iterator] ? init : Object.entries(init)) this.list.push([String(name), String(value)]);
  }
  tell() { if (this.owner) this.owner.search = this.toString(); }
  append(name, value) { this.list.push([String(name), String(value)]); this.tell(); }
  set(name, value) { const at = this.list.findIndex(item => item[0] === name); if (at < 0) return this.append(name, value); this.list = this.list.filter((item, index) => item[0] !== name || index === at); this.list[at][1] = String(value); this.tell(); }
  get(name) { const item = this.list.find(entry => entry[0] === name); return item ? item[1] : null; }
  getAll(name) { return this.list.filter(item => item[0] === name).map(item => item[1]); }
  has(name) { return this.list.some(item => item[0] === name); }
  delete(name) { this.list = this.list.filter(item => item[0] !== name); this.tell(); }
  sort() { this.list.sort((first, second) => first[0] < second[0] ? -1 : first[0] > second[0] ? 1 : 0); }
  forEach(action) { for (const [name, value] of this.list) action(value, name, this); }
  keys() { return this.list.map(item => item[0])[Symbol.iterator](); }
  values() { return this.list.map(item => item[1])[Symbol.iterator](); }
  entries() { return this.list[Symbol.iterator](); }
  get size() { return this.list.length; }
  [Symbol.iterator]() { return this.list[Symbol.iterator](); }
  toString() { const write = text => encodeURIComponent(text).replace(/%20/g, '+'); return this.list.map(([name, value]) => write(name) + '=' + write(value)).join('&'); }
}
class URL {
  constructor(address, base) {
    const whole = $.resolve(String(address), base === undefined ? '' : String(base), true);
    if (!whole) throw new TypeError('Invalid URL');
    this.take(whole);
  }
  take(whole) { const parts = $.parts(whole); hidden(this, { parts, params: null }); }
  get href() { const p = this.parts; return p.protocol + '//' + p.host + p.pathname + p.search + p.hash; }
  set href(value) { this.take(value); }
  get searchParams() { if (!this.params) { this.params = new URLSearchParams(this.parts.search); hidden(this.params, { owner: this }); } return this.params; }
  get origin() { return this.parts.origin; }
  get username() { return ''; }
  get password() { return ''; }
  toString() { return this.href; }
  toJSON() { return this.href; }
  static canParse(address, base) { return !!$.resolve(String(address), base === undefined ? '' : String(base), true); }
  static createObjectURL() { return ''; }
  static revokeObjectURL() {}
}
for (const part of ['protocol', 'host', 'hostname', 'port', 'pathname', 'search', 'hash']) Object.defineProperty(URL.prototype, part, { enumerable: true, get() { return this.parts[part]; }, set(value) { value = String(value); if (part === 'search' && value && value[0] !== '?') value = '?' + value; if (part === 'hash' && value && value[0] !== '#') value = '#' + value; this.parts[part] = value; } });
class FormData {
  constructor(form) { hidden(this, { list: [] }); if (form) for (const field of form.elements) { const type = field.type; if (!field.name || field.disabled || type === 'submit' || type === 'button' || (type === 'checkbox' || type === 'radio') && !field.checked) continue; this.list.push([field.name, field.value || (type === 'checkbox' ? 'on' : '')]); } }
  append(name, value) { this.list.push([name, String(value)]); }
  set(name, value) { this.delete(name); this.append(name, value); }
  get(name) { const item = this.list.find(entry => entry[0] === name); return item ? item[1] : null; }
  getAll(name) { return this.list.filter(item => item[0] === name).map(item => item[1]); }
  has(name) { return this.list.some(item => item[0] === name); }
  delete(name) { this.list = this.list.filter(item => item[0] !== name); }
  forEach(action) { for (const [name, value] of this.list) action(value, name, this); }
  entries() { return this.list[Symbol.iterator](); }
  [Symbol.iterator]() { return this.list[Symbol.iterator](); }
}
class AbortSignal extends EventTarget { constructor() { super(); this.aborted = false; } throwIfAborted() { if (this.aborted) throw new DOMException('Aborted', 'AbortError'); } }
class AbortController { constructor() { this.signal = new AbortSignal(); } abort() { if (this.signal.aborted) return; this.signal.aborted = true; this.signal.dispatchEvent(new Event('abort')); } }
class TextEncoder { get encoding() { return 'utf-8'; } encode(text = '') { const bytes = []; for (const letter of String(text)) { const code = letter.codePointAt(0); if (code < 128) bytes.push(code); else if (code < 2048) bytes.push(192 | code >> 6, 128 | code & 63); else if (code < 65536) bytes.push(224 | code >> 12, 128 | code >> 6 & 63, 128 | code & 63); else bytes.push(240 | code >> 18, 128 | code >> 12 & 63, 128 | code >> 6 & 63, 128 | code & 63); } return new Uint8Array(bytes); } }
class TextDecoder { decode(data) { if (!data) return ''; const bytes = data instanceof Uint8Array ? data : new Uint8Array(data.buffer || data); let text = ''; for (let at = 0; at < bytes.length;) { const first = bytes[at++]; const more = first < 128 ? 0 : first < 224 ? 1 : first < 240 ? 2 : 3; let code = more ? first & 63 >> more : first; for (let index = 0; index < more; ++index) code = code << 6 | bytes[at++] & 63; text += String.fromCodePoint(code <= 0x10FFFF ? code : 0xFFFD); } return text; } }
const digits = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
const btoa = text => { let result = ''; text = String(text); for (let at = 0; at < text.length; at += 3) { const a = text.charCodeAt(at), b = text.charCodeAt(at + 1), c = text.charCodeAt(at + 2); if (a > 255 || b > 255 || c > 255) throw new DOMException('Not Latin-1', 'InvalidCharacterError'); result += digits[a >> 2] + digits[(a & 3) << 4 | b >> 4] + (at + 1 < text.length ? digits[(b & 15) << 2 | c >> 6] : '=') + (at + 2 < text.length ? digits[c & 63] : '='); } return result; };
const atob = text => { let bits = 0, count = 0, result = ''; for (const letter of String(text).replace(/[\s=]/g, '')) { const value = digits.indexOf(letter); if (value < 0) throw new DOMException('Not base64', 'InvalidCharacterError'); bits = bits << 6 | value; count += 6; if (count >= 8) result += String.fromCharCode(bits >> (count -= 8) & 255); } return result; };

// ---- Observers ----

class MutationObserver {
  constructor(callback) { hidden(this, { callback, targets: [], records: [] }); }
  observe(node, options = {}) { this.targets.push({ node, options }); if (!observers.includes(this)) observers.push(this); }
  disconnect() { this.targets = []; this.records = []; observers = observers.filter(other => other !== this); }
  takeRecords() { const records = this.records; this.records = []; return records; }
}
// Tells once about everything it watches that is near the visible part, or whose place is not known yet.
const watchers = new Set();
class IntersectionObserver {
  constructor(callback, options = {}) { hidden(this, { callback, seen: new Map() }); this.root = options.root || null; this.rootMargin = options.rootMargin || '0px'; this.thresholds = [].concat(options.threshold || 0); }
  observe(target) { this.seen.set(target, null); watchers.add(this); $.listens('scroll'); later(look, 30); }
  unobserve(target) { this.seen.delete(target); }
  disconnect() { this.seen.clear(); watchers.delete(this); }
  takeRecords() { return []; }
  look() {
    const news = [], margin = 700;
    for (const [target, before] of this.seen) {
      const box = $.box(idOf(target)), isNear = !box || box[1] < $.height() + margin && box[1] + box[3] > -margin;
      if (before === isNear) continue;
      this.seen.set(target, isNear);
      const rect = target.getBoundingClientRect();
      news.push({ target, isIntersecting: isNear, intersectionRatio: isNear ? 1 : 0, boundingClientRect: rect, intersectionRect: rect, rootBounds: new DOMRect(0, 0, $.width(), $.height()), time: $.now() });
    }
    if (news.length) try { this.callback(news, this); } catch (error) { report(error); }
  }
}
const look = () => { for (const watcher of [...watchers]) watcher.look(); };
class ResizeObserver {
  constructor(callback) { hidden(this, { callback }); }
  observe(target) { later(() => { const rect = target.getBoundingClientRect(); try { this.callback([{ target, contentRect: rect, borderBoxSize: [{ inlineSize: rect.width, blockSize: rect.height }], contentBoxSize: [{ inlineSize: rect.width, blockSize: rect.height }] }], this); } catch (error) { report(error); } }, 30); }
  unobserve() {}
  disconnect() {}
}
class DOMParser { parseFromString(text) { const made = document.implementation.createHTMLDocument(); made.body.innerHTML = text; return made; } }

const quiet = level => (...items) => $.log(level, items.map(item => { try { return typeof item === 'string' ? item : item instanceof Error ? String(item) : JSON.stringify(item) || String(item); } catch (error) { return String(item); } }).join(' ').slice(0, 300));
const console = { log: quiet('note'), info: quiet('note'), debug() {}, warn: quiet('note'), error: quiet('error'), trace() {}, table() {}, group() {}, groupCollapsed() {}, groupEnd() {}, time() {}, timeEnd() {}, timeLog() {}, count() {}, dir() {}, assert() {} };
const mediaApplies = query => ({ matches: $.media(String(query)), media: String(query), onchange: null, addListener() {}, removeListener() {}, addEventListener() {}, removeEventListener() {}, dispatchEvent() { return false; } });
const CSS = { escape: text => String(text).replace(/[^a-zA-Z0-9_\-\u0080-\uffff]/g, letter => '\\' + letter), supports: () => false };
const computed = element => new Proxy({}, { get: (target, name) => name === 'getPropertyValue' ? property => $.style(idOf(element), property) : typeof name === 'string' ? $.style(idOf(element), toHyphens(name)) : undefined });
const scrollPage = (x, y) => $.scrollTo(typeof x === 'object' && x ? +x.top || 0 : +y || 0);

const agent = $.agent();
const names = { Event, CustomEvent, UIEvent, MouseEvent, PointerEvent, KeyboardEvent, FocusEvent, InputEvent, ProgressEvent, MessageEvent, EventTarget, Node, NodeList, HTMLCollection: NodeList, CharacterData, Text, Comment, DocumentFragment, Element, HTMLElement, Document, HTMLDocument: Document, DOMTokenList, DOMRect,
  HTMLAnchorElement, HTMLImageElement, HTMLScriptElement, HTMLLinkElement, HTMLStyleElement, HTMLIFrameElement, HTMLTemplateElement, HTMLInputElement, HTMLTextAreaElement, HTMLButtonElement, HTMLSelectElement, HTMLOptionElement, HTMLFormElement, HTMLDetailsElement, HTMLDialogElement, HTMLMediaElement,
  HTMLVideoElement: HTMLMediaElement, HTMLAudioElement: HTMLMediaElement, HTMLCanvasElement, HTMLTableElement, HTMLTableRowElement, HTMLTableCellElement, HTMLUnknownElement: HTMLElement, ShadowRoot: DocumentFragment,
  Headers, Request, Response, fetch, XMLHttpRequest, URL, URLSearchParams, FormData, AbortController, AbortSignal, TextEncoder, TextDecoder, MutationObserver, IntersectionObserver, ResizeObserver, DOMParser, btoa, atob, console, CSS,
  setTimeout, setInterval, clearTimeout: clearTimer, clearInterval: clearTimer, requestAnimationFrame: action => later(() => action($.now()), 40), cancelAnimationFrame: clearTimer, requestIdleCallback: action => later(() => action({ didTimeout: false, timeRemaining: () => 10 }), 60), cancelIdleCallback: clearTimer,
  structuredClone: value => value === undefined ? undefined : JSON.parse(JSON.stringify(value)), matchMedia: mediaApplies, getComputedStyle: computed, scrollTo: scrollPage, scroll: scrollPage, scrollBy: (x, y) => $.scrollTo($.scrollY() + (typeof x === 'object' && x ? +x.top || 0 : +y || 0)),
  alert: text => { $.tell(String(text)); }, confirm: () => false, prompt: () => null, open: address => { if (address) $.go(String(address), false); return null; }, close() {}, print() {}, focus() {}, blur() {}, stop() {}, postMessage() {}, getSelection: () => ({ toString: () => '', removeAllRanges() {}, addRange() {}, rangeCount: 0, isCollapsed: true }),
  history, localStorage: makeStorage(), sessionStorage: makeStorage(), name: '', closed: false, opener: null, length: 0, isSecureContext: true, origin: $.parts($.address()).origin,
  screen: { width: $.width(), height: $.height(), availWidth: $.width(), availHeight: $.height(), colorDepth: 16, pixelDepth: 16, orientation: { type: 'portrait-primary', angle: 0, addEventListener() {} } },
  navigator: { userAgent: agent, appVersion: agent, appName: 'Netscape', appCodeName: 'Mozilla', product: 'Gecko', platform: 'CyborgOS', vendor: '', language: 'en', languages: ['en'], onLine: true, cookieEnabled: true, doNotTrack: '1', globalPrivacyControl: true, maxTouchPoints: 1, hardwareConcurrency: 1, plugins: [], mimeTypes: [], sendBeacon: () => false, javaEnabled: () => false, permissions: { query: () => Promise.resolve({ state: 'denied' }) } },
  crypto: { getRandomValues(list) { for (let index = 0; index < list.length; ++index) list[index] = $.random(); return list; }, randomUUID: () => 'xxxxxxxx-xxxx-4xxx-8xxx-xxxxxxxxxxxx'.replace(/x/g, () => ($.random() & 15).toString(16)) },
  customElements: { define() {}, get() {}, whenDefined: () => new Promise(() => {}), upgrade() {} },
  Image: function (width, height) { const image = document.createElement('img'); if (width) image.width = width; if (height) image.height = height; return image; },
  Option: function (text = '', value) { const option = document.createElement('option'); option.text = text; if (value !== undefined) option.value = value; return option; },
};
hidden(G, names);
for (const method of ['addEventListener', 'removeEventListener', 'dispatchEvent']) hidden(G, { [method]: EventTarget.prototype[method].bind(G) });
withHandlers(G, ['load', 'DOMContentLoaded', 'scroll', 'resize', 'error', 'hashchange', 'popstate', 'beforeunload', 'pageshow', 'message', 'unhandledrejection', 'click', 'keydown']);
for (const name of ['window', 'self', 'top', 'parent', 'frames']) hidden(G, { [name]: G });
Object.defineProperty(G, 'document', { value: document, configurable: true });
Object.defineProperty(G, 'location', { get: () => location, set: value => { location.href = value; }, configurable: true });
for (const [name, read] of Object.entries({ innerWidth: () => $.width(), innerHeight: () => $.height(), outerWidth: () => $.width(), outerHeight: () => $.height(), devicePixelRatio: () => $.scale(), scrollX: () => 0, scrollY: () => $.scrollY(), pageXOffset: () => 0, pageYOffset: () => $.scrollY() })) Object.defineProperty(G, name, { get: read, set() {}, configurable: true });

// ---- What the browser calls ----

// Old scripts use elements by their id alone. A variable of the same name takes the place of it.
const nameElements = () => {
  for (const id of $.newIds()) {
    if (!(id in G)) Object.defineProperty(G, id, { get: () => wrap($.byId(id)) ?? undefined, set: value => { Object.defineProperty(G, id, { value, writable: true, enumerable: true, configurable: true }); }, configurable: true });
  }
};
const tellOf = (target, type, init) => target.dispatchEvent(new Event(type, init));
return {
  enter(id) { if (id) nameElements(); current = id ? wrap(id) : null; if (current) (current[own] || (current[own] = {})).hasStarted = true; },
  parsed() { nameElements(); state = 'interactive'; tellOf(document, 'readystatechange'); tellOf(document, 'DOMContentLoaded', { bubbles: true }); },
  loaded() { state = 'complete'; tellOf(document, 'readystatechange'); tellOf(G, 'load'); tellOf(G, 'pageshow'); },
  scriptDone(id, isFine) { const item = wrap(id); if (item) item.dispatchEvent(new Event(isFine ? 'load' : 'error')); },
  dispatch(id, type, init) {
    const target = id ? wrap(id) : type === 'scroll' ? document : G;
    if (type === 'scroll') { look(); tellOf(G, 'scroll'); }
    const Kind = type === 'click' ? MouseEvent : /^key/.test(type) ? KeyboardEvent : type === 'input' ? InputEvent : Event;
    const event = new Kind(type, Object.assign({ bubbles: type !== 'load' && type !== 'scroll', cancelable: type === 'click' || type === 'submit' || /^key/.test(type), button: 0, buttons: 0, view: G }, init));
    hidden(event, { isTrusted: true });
    return !target.dispatchEvent(event);
  },
  runTimers,
  answer,
};
}))JS"
