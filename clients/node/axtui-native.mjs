// Native desktop features for terminal programs running in AXTUI Desktop (docs/native-api.md).
//
//   import { connect } from './axtui-native.mjs'
//   const app = await connect()
//   app.menu([{ title: 'File', items: [{ id: 'open', title: 'Open…', key: 'cmd+o' }] }])
//   app.on('menu', async ({ id }) => { if (id === 'open') load(await app.openFile()) })
//
// In any other terminal connect() still gives an app: its `available` is false and its calls do nothing. No
// dependencies, so it can be copied into a project. It doesn't keep the process running by itself.
import { EventEmitter } from 'node:events'
import { Socket } from 'node:net'

class App extends EventEmitter {
  available = false
  features = new Set()
  #socket
  #waiting = new Map()
  #next = 1

  constructor(socket) {
    super()
    this.#socket = socket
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
    this.#socket.write(JSON.stringify({ t, ...fields }) + '\n')
    return true
  }

  #dialog(kind, options = {}) {
    const id = `dialog-${this.#next++}`
    return new Promise((resolve, reject) => {
      if (!this.send('dialog', { ...options, id, kind })) return resolve([])
      this.#socket.ref() // an open dialog does keep the process running
      this.#waiting.set(id, (m) => (m.error ? reject(new Error(m.error)) : resolve(m.paths ?? [])))
    })
  }

  _receive(m) {
    if (m.t === 'dialog' && this.#waiting.has(m.id)) {
      this.#waiting.get(m.id)(m)
      this.#waiting.delete(m.id)
      if (!this.#waiting.size) this.#socket.unref()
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
  const fd = Number(process.env.AXTUI_DIRECT)
  delete process.env.AXTUI_DIRECT // so programs this one starts don't use it too
  if (!Number.isInteger(fd) || fd < 3) return Promise.resolve(new App(null))
  return new Promise((resolve) => {
    let socket
    try {
      socket = new Socket({ fd, readable: true, writable: true })
    } catch {
      return resolve(new App(null))
    }
    const app = new App(socket)
    let buffer = ''
    const timer = setTimeout(() => resolve(app), timeout)
    const gone = () => { app._gone(); clearTimeout(timer); resolve(app) }
    socket.setEncoding('utf8')
    socket.on('data', (chunk) => {
      buffer += chunk
      const lines = buffer.split('\n')
      buffer = lines.pop()
      for (const line of lines) {
        const m = JSON.parse(line)
        if (m.t === 'hello') {
          app.features = new Set(m.features ?? [])
          app.available = true
          clearTimeout(timer)
          socket.unref()
          resolve(app)
        } else app._receive(m)
      }
    })
    socket.on('error', gone)
    socket.on('close', gone)
    socket.write('{"t":"hello","version":1,"draw":false}\n')
  })
}
