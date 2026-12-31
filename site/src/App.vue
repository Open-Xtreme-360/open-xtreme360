<script setup>
import { computed, ref, watch, watchEffect } from 'vue'
import LookPicker from './LookPicker.vue'
import Tour from './Tour.vue'
import { ACCENTS, GROUNDS } from './looks'
import { TEXTS } from './texts'

const REPO = 'https://github.com/msntsroot/xtreme360'
const FRAME_MS = 1000 / 60

function firstLanguage() {
  try {
    const saved = localStorage.getItem('language')
    if (saved in TEXTS) return saved
  } catch { /* storage can be off */ }
  return navigator.language.toLowerCase().startsWith('pt') ? 'pt-BR' : 'en'
}

const language = ref(firstLanguage())
const t = computed(() => TEXTS[language.value])
const accent = ref(0)
const ground = ref(0)
const look = computed(() => `${import.meta.env.BASE_URL}looks/${language.value}/look-${accent.value}-${ground.value}.webp`)
const number = (value) => value.toLocaleString(language.value, { minimumFractionDigits: 1 })

watchEffect(() => {
  document.documentElement.lang = language.value
  document.title = t.value.title
  const { top, bottom, surface } = GROUNDS[ground.value]
  const colors = { accent: ACCENTS[accent.value], top, bottom, surface }
  for (const [name, color] of Object.entries(colors)) document.documentElement.style.setProperty(`--${name}`, color)
})
watch(language, (chosen) => {
  try {
    localStorage.setItem('language', chosen)
  } catch { /* storage can be off */ }
})
</script>

<template>
  <header class="top">
    <a class="name" href="#top">Xtreme360</a>
    <nav>
      <a class="anchor" href="#tour">{{ t.nav.tour }}</a>
      <a class="anchor" href="#install">{{ t.nav.install }}</a>
      <a :href="REPO">{{ t.nav.source }}</a>
      <span class="languages">
        <button v-for="(name, code) in { en: 'English', 'pt-BR': 'Português' }" :key="code" type="button" :lang="code"
          :aria-label="name" :aria-pressed="language === code" @click="language = code">{{ code.slice(0, 2).toUpperCase() }}</button>
      </span>
    </nav>
  </header>

  <main id="top">
    <section class="hero">
      <div class="pitch">
        <h1>{{ t.headline }}</h1>
        <div>
          <p>{{ t.intro }}</p>
          <p class="actions">
            <a class="button" :href="`${REPO}/releases`">{{ t.download }}</a>
            <a class="button quiet" :href="`${REPO}/blob/main/docs/${t.guideFile}`">{{ t.guide }}</a>
          </p>
        </div>
      </div>
      <img class="screen" :src="look" :alt="t.screenAlt" width="1280" height="720" fetchpriority="high">
      <LookPicker v-model:accent="accent" v-model:ground="ground" :t="t" />
    </section>

    <Tour id="tour" :t="t" :language="language" />

    <section class="speed">
      <div>
        <h2>{{ t.speedTitle }}</h2>
        <p>{{ t.speedText }}</p>
      </div>
      <dl>
        <div v-for="part in t.speed" :key="part.name">
          <dt>{{ part.name }}</dt>
          <dd><strong>{{ number(part.ms) }} ms</strong> {{ t.budget }}</dd>
          <span class="bar" aria-hidden="true"><i :style="{ width: `${part.ms / FRAME_MS * 100}%` }"></i></span>
        </div>
        <p class="note">{{ t.speedNote }}</p>
      </dl>
    </section>

    <section id="install">
      <h2>{{ t.installTitle }}</h2>
      <p>{{ t.installNeed }}</p>
      <div class="install">
        <ol>
          <li v-for="step in t.steps" :key="step.name">
            <h3>{{ step.name }}</h3>
            <p>{{ step.text }}</p>
          </li>
        </ol>
        <div class="tree">
          <p>Hdd1:\</p>
          <dl>
            <template v-for="[folder, what] in t.tree" :key="folder">
              <dt>{{ folder }}</dt>
              <dd>{{ what }}</dd>
            </template>
          </dl>
        </div>
      </div>
      <a class="button quiet" :href="`${REPO}/blob/main/docs/${t.guideFile}`">{{ t.fullGuide }}</a>
    </section>

    <section>
      <h2>{{ t.stateTitle }}</h2>
      <dl class="state">
        <div v-for="part in t.state" :key="part.name">
          <dt>{{ part.name }}</dt>
          <dd>{{ part.text }}</dd>
        </div>
      </dl>
      <p class="actions">
        <a class="button quiet" :href="`${REPO}/issues`">{{ t.issues }}</a>
        <a class="button quiet" :href="`${REPO}/tree/main/lang`">{{ t.translate }}</a>
      </p>
    </section>
  </main>

  <footer>
    <p>{{ t.license }} <a :href="REPO">github.com/msntsroot/xtreme360</a></p>
    <p>{{ t.disclaimer }}</p>
  </footer>
</template>
