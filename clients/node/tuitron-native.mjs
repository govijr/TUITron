// Native desktop features for terminal programs running in TUItron Desktop (docs/native-api.md).
//
//   import { connect } from './tuitron-native.mjs'
//   const app = await connect()
//   app.menu([{ title: 'File', items: [{ id: 'open', title: 'Open…', key: 'cmd+o' }] }])
//   app.on('menu', async ({ id }) => { if (id === 'open') load(await app.openFile()) })
//
// In any other terminal connect() still gives an app: its `available` is false and its calls do nothing. No
// dependencies, so it can be copied into a project. It doesn't keep the process running by itself.
import { EventEmitter } from 'node:events'
import { Socket, connect as open } from 'node:net'

class App extends EventEmitter {
  available = false
  features = new Set()
  #reader
  #writer
  #waiting = new Map()
  #next = 1

  constructor(reader, writer) {
    super()
    this.#reader = reader
    this.#writer = writer
  }

  // Events: 'menu', 'notify', 'setting' and 'close', each with its message.
  menu(menus) { return this.send('menu', { menus }) }
  badge(text = '') { return this.send('badge', { text: String(text) }) }
  /** From 0 to 1; null takes it away. */
  progress(value = null) { return this.send('progress', { value }) }
  notify(title, body = '', { id = '', actions = [] } = {}) { return this.send('notify', { title, body, id, actions }) }
  settings(fields, { title = 'Settings', open = false } = {}) { return this.send('settings', { fields, title, open }) }
  show() { return this.send('window', { action: 'show' }) }
  hide() { return this.send('window', { action: 'hide' }) }

  /** The paths chosen: [] if none. */
  openFile(options) { return this.#dialog('open', options) }
  saveFile(options) { return this.#dialog('save', options) }
  chooseFolder(options) { return this.#dialog('folder', options) }

  /** Any message, including ones this file doesn't know. True if this window acts on it. */
  send(t, fields = {}) {
    if (!this.available || !this.features.has(t)) return false
    this.#writer.write(JSON.stringify({ t, ...fields }) + '\n')
    return true
  }

  #dialog(kind, options = {}) {
    const id = `dialog-${this.#next++}`
    return new Promise((resolve, reject) => {
      if (!this.send('dialog', { ...options, id, kind })) return resolve([])
      this.#reader.ref() // an open dialog does keep the process running
      this.#waiting.set(id, (m) => (m.error ? reject(new Error(m.error)) : resolve(m.paths ?? [])))
    })
  }

  _receive(m) {
    if (m.t === 'dialog' && this.#waiting.has(m.id)) {
      this.#waiting.get(m.id)(m)
      this.#waiting.delete(m.id)
      if (!this.#waiting.size) this.#reader.unref()
    } else if (['menu', 'notify', 'setting', 'close'].includes(m.t)) this.emit(m.t, m)
  }

  _gone() {
    this.available = false
    for (const done of this.#waiting.values()) done({ paths: [] })
    this.#waiting.clear()
  }
}

/** Connects to the window, or gives an app whose calls do nothing. Call it once, early on. */
export function connect(timeout = 2000) {
  const where = process.env.TUITRON_DIRECT ?? ''
  delete process.env.TUITRON_DIRECT // so programs this one starts don't use it too
  const pipes = where.startsWith('\\\\') // on Windows, a pair of named pipes; elsewhere, a descriptor
  if (!pipes && !(Number(where) >= 3)) return Promise.resolve(new App())
  return new Promise((resolve) => {
    let reader, writer
    try {
      if (pipes) [reader, writer] = [open(where + '-out'), open(where + '-in')]
      else reader = writer = new Socket({ fd: Number(where), readable: true, writable: true })
    } catch {
      return resolve(new App())
    }
    const app = new App(reader, writer)
    let buffer = ''
    const timer = setTimeout(() => resolve(app), timeout)
    const gone = () => { app._gone(); clearTimeout(timer); resolve(app) }
    reader.setEncoding('utf8')
    reader.on('data', (chunk) => {
      buffer += chunk
      const lines = buffer.split('\n')
      buffer = lines.pop()
      for (const line of lines) {
        const m = JSON.parse(line)
        if (m.t === 'hello') {
          app.features = new Set(m.features ?? [])
          app.available = true
          clearTimeout(timer)
          reader.unref()
          writer.unref()
          resolve(app)
        } else app._receive(m)
      }
    })
    for (const s of new Set([reader, writer])) s.on('error', gone).on('close', gone)
    writer.write('{"t":"hello","version":1,"draw":false}\n')
  })
}
