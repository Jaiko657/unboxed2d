import { readFileSync } from 'node:fs'
import { defineConfig } from 'vitepress'
import llmstxt, { copyOrDownloadAsMarkdownButtons } from 'vitepress-plugin-llms'

const site = 'https://jaiko657.github.io'
const repo = 'https://github.com/Jaiko657/unboxed2d'
const pages = JSON.parse(readFileSync(new URL('../reference/pages.json', import.meta.url), 'utf8'))
const description = "Box2D's physics without Box2D's world. A drop-in C library that works on your data."

export default defineConfig({
  title: 'Unboxed2D',
  description,
  base: '/unboxed2d/',
  lang: 'en',
  lastUpdated: true,
  sitemap: { hostname: site + '/unboxed2d/' },
  ignoreDeadLinks: [/^\/demo\//],
  markdown: { config: (md) => void md.use(copyOrDownloadAsMarkdownButtons) },
  vite: { plugins: [llmstxt({ domain: site, description })] },
  themeConfig: {
    search: { provider: 'local' },
    socialLinks: [{ icon: 'github', link: repo }],
    editLink: { pattern: repo + '/edit/develop/docs/:path' },
    outline: [2, 3],
    nav: [
      { text: 'Guide', link: '/guide/quickstart' },
      { text: 'API reference', link: '/reference/' },
      { text: 'Demo', link: '/demo/index.html', target: '_self' },
    ],
    sidebar: [
      {
        text: 'Start',
        items: [
          { text: 'Quickstart', link: '/guide/quickstart' },
          { text: 'Install', link: '/guide/install' },
          { text: 'Coming from Box2D', link: '/guide/from-box2d' },
          { text: 'Use it with an LLM', link: '/guide/llms' },
        ],
      },
      {
        text: 'Guide',
        items: [
          { text: 'Your data', link: '/guide/your-data' },
          { text: 'Moving things', link: '/guide/moving-things' },
          { text: 'Shapes and surfaces', link: '/guide/shapes' },
          { text: 'Levels, tiles and ropes', link: '/guide/levels' },
          { text: 'Contacts', link: '/guide/contacts' },
          { text: 'Joints', link: '/guide/joints' },
          { text: 'Queries', link: '/guide/queries' },
          { text: 'Characters', link: '/guide/characters' },
          { text: 'Memory and snapshots', link: '/guide/memory' },
          { text: 'Units and tuning', link: '/guide/units' },
          { text: 'Speed and limits', link: '/guide/speed' },
          { text: 'When something is wrong', link: '/guide/troubleshooting' },
          { text: 'Why it is like this', link: '/guide/design' },
        ],
      },
      { text: 'Examples', items: pages.examples },
      { text: 'API reference', items: [{ text: 'All of it', link: '/reference/' }, ...pages.reference] },
    ],
  },
})
