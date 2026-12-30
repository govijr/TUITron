const { app, BrowserWindow } = require('electron')
app.whenReady().then(() => {
  const w = new BrowserWindow({ width: 960, height: 572, titleBarStyle: 'hiddenInset', backgroundColor: '#f6f1e7', title: 'Magazine' })
  w.loadFile('index.html')
})
app.on('window-all-closed', () => app.quit())
