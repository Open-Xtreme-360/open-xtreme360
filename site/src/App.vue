<script setup>
import { computed, ref, watchEffect } from 'vue'
import Languages from './Languages.vue'
import LookPicker from './LookPicker.vue'
import Tour from './Tour.vue'
import { useLanguage } from './language'
import { ACCENTS, GROUNDS } from './looks'
import { PLUGINS } from './plugins/texts'
import { TEXTS } from './texts'

const BASE = import.meta.env.BASE_URL
const REPO = 'https://github.com/Open-Xtreme-360/open-xtreme360'

const { language, t } = useLanguage(TEXTS)
const accent = ref(0)
const ground = ref(0)
const look = computed(() => `${BASE}looks/${language.value}/look-${accent.value}-${ground.value}.webp`)

watchEffect(() => {
  const { top, bottom, surface } = GROUNDS[ground.value]
  const colors = { accent: ACCENTS[accent.value], top, bottom, surface }
  for (const [name, color] of Object.entries(colors)) document.documentElement.style.setProperty(`--${name}`, color)
})
</script>

<template>
  <header class="top">
    <a class="name" href="#top">Xtreme360</a>
    <nav>
      <a class="anchor" href="#tour">{{ t.nav.tour }}</a>
      <a class="anchor" href="#install">{{ t.nav.install }}</a>
      <a :href="REPO">{{ t.nav.source }}</a>
      <Languages v-model="language" />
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

    <section id="plugins">
      <h2>{{ t.pluginsTitle }}</h2>
      <p>{{ t.pluginsText }}</p>
      <ul class="plugins">
        <li v-for="(plugin, id) in PLUGINS" :key="id">
          <a :href="`${BASE}${id}/`">
            <h3>{{ plugin[language].name }}</h3>
            <p>{{ plugin[language].intro }}</p>
          </a>
        </li>
      </ul>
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
      <p class="actions">
        <a class="button quiet" :href="`${REPO}/blob/main/docs/${t.guideFile}`">{{ t.fullGuide }}</a>
        <a class="button quiet" :href="`${REPO}/blob/main/docs/${t.pluginFile}`">{{ t.plugins }}</a>
        <a class="button quiet" :href="`${BASE}server/`">{{ t.server }}</a>
        <a class="button quiet" :href="`${REPO}/issues`">{{ t.issues }}</a>
      </p>
    </section>
  </main>

  <footer>
    <p>{{ t.license }} <a :href="REPO">github.com/Open-Xtreme-360/open-xtreme360</a></p>
    <p>{{ t.disclaimer }}</p>
  </footer>
</template>
