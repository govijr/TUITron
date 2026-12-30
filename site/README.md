# TUItron's site

One page of documentation, built with Vite and React. It shares its design with [pikachu.sh](https://www.pikachu.sh).
Requires Node.js 20.19+ or 22.12+. From the repository root:

```sh
npm ci --prefix site
npm run dev --prefix site      # open the address it prints
npm test --prefix site         # builds into site/dist, and checks links and images
```

`pages.js` holds the documentation, `src/` the components and `style.css` the styles. The wordmark and logo are drawn in
`src/pixel.jsx`. `public/og.png` is the image shown with links to the site: after changing `og/`, the headline or the logo,
save it again with `npm run og --prefix site` (needs Chrome). Govi Sans and Govi Mono, both OFL, are in `fonts/`.
