<script setup>
import { computed, nextTick, ref } from 'vue'

const props = defineProps({ t: { type: Object, required: true }, language: { type: String, required: true } })

const PICTURES = import.meta.glob('../../docs/screens/**/*.png', { eager: true, query: '?url', import: 'default' })
const picture = (screen) => PICTURES[`../../docs/screens/${props.language === 'en' ? '' : `${props.language}/`}${screen}.png`]

const tab = ref(0)
const item = ref(0)
const tabs = ref([])
const items = computed(() => props.t.tour[tab.value].items)
const shown = computed(() => items.value[item.value])

function open(to, focus = false) {
  tab.value = (to + props.t.tour.length) % props.t.tour.length
  item.value = 0
  nextTick(() => {
    const button = tabs.value[tab.value]
    if (focus) button.focus({ preventScroll: true })
    button.scrollIntoView({ block: 'nearest', inline: 'nearest' }) // the row scrolls sideways on a phone
  })
}

function onKey(event) {
  const step = { ArrowLeft: -1, ArrowRight: 1 }[event.key]
  if (!step) return
  event.preventDefault()
  open(tab.value + step, true)
}
</script>

<template>
  <section class="tour">
    <h2>{{ t.tourTitle }}</h2>
    <div class="tabs">
      <button type="button" class="bumper" :aria-label="t.previous" @click="open(tab - 1)">LB</button>
      <div role="tablist" :aria-label="t.tourTitle" @keydown="onKey">
        <button v-for="(entry, i) in t.tour" :id="`tab-${i}`" :key="i" ref="tabs" type="button" role="tab" :aria-selected="tab === i"
          :tabindex="tab === i ? 0 : -1" aria-controls="tour-panel" @click="open(i)">{{ entry.tab }}</button>
      </div>
      <button type="button" class="bumper" :aria-label="t.next" @click="open(tab + 1)">RB</button>
    </div>
    <div id="tour-panel" class="panel" role="tabpanel" :aria-labelledby="`tab-${tab}`">
      <div class="items">
        <button v-for="(entry, i) in items" :key="entry.screen" type="button" :aria-pressed="item === i" @click="item = i">
          {{ entry.name }} <kbd v-if="entry.button" :class="entry.button">{{ entry.button }}</kbd>
        </button>
      </div>
      <figure>
        <img class="screen" :src="picture(shown.screen)" :alt="shown.name" width="1280" height="720" loading="lazy">
        <figcaption>{{ shown.text }}</figcaption>
      </figure>
    </div>
    <p class="note">{{ t.tourNote }}</p>
  </section>
</template>
