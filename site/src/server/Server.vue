<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<script setup>
import { ref } from 'vue'
import Languages from '../Languages.vue'
import { useLanguage } from '../language'
import { check } from './check'
import { TEXTS } from './texts'

const REPO = 'https://github.com/Open-Xtreme-360/open-xtreme360-server'
const HOME = import.meta.env.BASE_URL
const SHOWN = 8
const INDEX = `{
  "format": "xtreme360-games-1",
  "name": "My shelf",
  "streaming": false,
  "games": [{
    "id": "he-run",
    "name": "He Run",
    "system": "PS1",
    "size": 1281908,
    "files": "lists/he-run.json",
    "path": "Roms/PS1/He Run/He Run.cue"
  }]
}`
const FILES = `{
  "block": 4194304,
  "files": [
    { "path": "Roms/PS1/He Run/HERUN.ISO",
      "size": 1281840,
      "blocks": ["3b1f… (64)"] },
    { "path": "Roms/PS1/He Run/He Run.cue",
      "size": 68,
      "blocks": ["9ac0… (64)"] }
  ]
}`

const { language, t } = useLanguage(TEXTS)
const result = ref(null)

async function choose(event) {
  const [file] = event.target.files
  if (file) result.value = { name: file.name, ...check(await file.text()) }
  event.target.value = '' // so the same one can be chosen again, once fixed
}
</script>

<template>
  <header class="top">
    <a class="name" :href="HOME">Xtreme360</a>
    <nav>
      <a class="anchor" href="#format">{{ t.nav.format }}</a>
      <a class="anchor" href="#check">{{ t.nav.check }}</a>
      <a :href="REPO">GitHub</a>
      <Languages v-model="language" />
    </nav>
  </header>

  <main>
    <section class="hero pitch">
      <h1>{{ t.headline }}</h1>
      <div>
        <p>{{ t.intro }}</p>
        <p class="actions"><a class="button" :href="REPO">{{ t.download }}</a> <a class="button quiet" :href="`${REPO}/blob/main/docs/${t.guideFile}`">{{ t.guide }}</a></p>
      </div>
    </section>
    <p class="purpose">{{ t.note }}</p>

    <section>
      <h2>{{ t.stepsTitle }}</h2>
      <div class="install">
        <ol>
          <li v-for="step in t.steps" :key="step.name">
            <h3>{{ step.name }}</h3>
            <p>{{ step.text }}</p>
            <pre v-if="step.code"><code>{{ step.code }}</code></pre>
          </li>
        </ol>
        <div class="tree">
          <dl>
            <template v-for="[folder, what] in t.tree" :key="folder">
              <dt>{{ folder }}</dt>
              <dd>{{ what }}</dd>
            </template>
          </dl>
        </div>
      </div>
    </section>

    <section id="format">
      <h2>{{ t.formatTitle }}</h2>
      <p>{{ t.formatText }}</p>
      <div class="formats">
        <figure>
          <pre><code>{{ INDEX }}</code></pre>
          <figcaption>{{ t.indexText }}</figcaption>
        </figure>
        <figure>
          <pre><code>{{ FILES }}</code></pre>
          <figcaption>{{ t.filesText }}</figcaption>
        </figure>
      </div>
      <p>{{ t.schema }}: <a :href="`${HOME}server/games.schema.json`">games.json</a>, <a :href="`${HOME}server/files.schema.json`">{{ 'lists/*.json' }}</a></p>
    </section>

    <section id="covers">
      <h2>{{ t.coversTitle }}</h2>
      <p>{{ t.coversText }}</p>
      <div class="tree">
        <dl>
          <template v-for="[file, what] in t.covers" :key="file">
            <dt>{{ file }}</dt>
            <dd>{{ what }}</dd>
          </template>
        </dl>
      </div>
    </section>

    <section id="check">
      <h2>{{ t.checkTitle }}</h2>
      <p>{{ t.checkText }}</p>
      <p class="actions">
        <label class="button file">{{ t.choose }}<input type="file" accept=".json,application/json" @change="choose"></label>
      </p>
      <div v-if="result" class="result" role="status">
        <h3>{{ result.name }}</h3>
        <p v-if="!result.problems.length">{{ (result.kind === 'index' ? t.goodIndex : t.goodFiles).replace('{0}', result.count) }}</p>
        <ul v-else>
          <li v-for="([problem, where], i) in result.problems.slice(0, SHOWN)" :key="i"><code v-if="where">{{ where }}</code> {{ t.problems[problem] }}</li>
          <li v-if="result.problems.length > SHOWN">{{ t.more.replace('{0}', result.problems.length - SHOWN) }}</li>
        </ul>
      </div>
    </section>
  </main>

  <footer>
    <p>{{ t.license }} <a :href="REPO">github.com/Open-Xtreme-360/open-xtreme360-server</a></p>
    <p>{{ t.disclaimer }} <a :href="`${HOME}legal/`">{{ t.legal }}</a></p>
  </footer>
</template>
