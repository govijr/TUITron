process.on('uncaughtException', (e) => { console.error('ERR', e.message); process.exit(1) })
const { app, BrowserWindow, ipcMain } = require('electron'); const pty = require('node-pty'); const path = require('path')
app.whenReady().then(() => {
  const w = new BrowserWindow({ width: 960, height: 572, titleBarStyle: 'hiddenInset', backgroundColor: '#16161a', webPreferences: { nodeIntegration: true, contextIsolation: false, backgroundThrottling: false } })
  w.loadFile('index.html'); app.focus({ steal: true })
  ipcMain.once('ready', (e, { cols, rows }) => {
    const p = pty.spawn(process.env.PROG, (process.env.PROG_ARGS || '').split(' ').filter(Boolean), { name: 'xterm-256color', cols, rows, cwd: '/tmp', env: process.env })
    p.onData((d) => w.webContents.send('data', d)); ipcMain.on('input', (_, d) => p.write(d)); p.onExit(() => { if (!process.env.STAY) app.quit() })
  })
})
