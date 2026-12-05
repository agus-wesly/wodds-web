<script setup lang="ts">
// JSON editor (CodeMirror) with colors from Theme::Color::Json* in src/theme.h
import { onBeforeUnmount, onMounted, ref, watch } from 'vue'
import { defaultKeymap, history, historyKeymap, indentWithTab } from '@codemirror/commands'
import { json } from '@codemirror/lang-json'
import { HighlightStyle, bracketMatching, indentUnit, syntaxHighlighting } from '@codemirror/language'
import { Compartment, EditorState } from '@codemirror/state'
import { EditorView, highlightActiveLine, highlightActiveLineGutter, keymap, lineNumbers } from '@codemirror/view'
import { tags } from '@lezer/highlight'

// readonly: the text can be selected and copied but not edited (the Monitor, and the Publisher while publishing)
const props = defineProps<{ modelValue: string; readonly?: boolean }>()
const emit = defineEmits<{ 'update:modelValue': [text: string] }>()

const host = ref<HTMLElement>()
let view: EditorView
const readOnly = new Compartment() // lets `readonly` change after the editor was created

const theme = EditorView.theme(
  {
    '&': { height: '100%', color: 'var(--color-text)', backgroundColor: 'var(--color-bg)' },
    '&.cm-focused': { outline: 'none' },
    '.cm-scroller': { fontFamily: 'var(--font-mono)', fontSize: '0.95em', lineHeight: '1.5' },
    '.cm-content': { caretColor: 'var(--color-text)' },
    '.cm-cursor': { borderLeftColor: 'var(--color-text)' },
    '.cm-gutters': { color: 'var(--color-muted)', backgroundColor: 'var(--color-bg)', border: 'none' },
    '.cm-activeLineGutter': { color: 'var(--color-text)', backgroundColor: 'transparent' },
    '.cm-activeLine': { backgroundColor: 'color-mix(in srgb, var(--color-text) 5%, transparent)' },
    '&.cm-focused .cm-selectionBackground, .cm-selectionBackground, .cm-content ::selection': {
      backgroundColor: 'rgb(240 176 62 / 0.25)',
    },
    '&.cm-focused .cm-matchingBracket': { backgroundColor: 'var(--color-active)' },
  },
  { dark: true },
)

const highlight = HighlightStyle.define([
  { tag: tags.propertyName, color: 'var(--color-json-key)' },
  { tag: tags.string, color: 'var(--color-json-string)' },
  { tag: tags.number, color: 'var(--color-json-number)' },
  { tag: [tags.bool, tags.null], color: 'var(--color-json-keyword)' },
  { tag: [tags.punctuation, tags.separator, tags.bracket], color: 'var(--color-muted)' },
])

onMounted(() => {
  view = new EditorView({
    parent: host.value,
    doc: props.modelValue,
    extensions: [
      lineNumbers(),
      highlightActiveLine(),
      highlightActiveLineGutter(),
      history(),
      bracketMatching(),
      indentUnit.of('    '),
      keymap.of([...defaultKeymap, ...historyKeymap, indentWithTab]),
      json(),
      syntaxHighlighting(highlight),
      theme,
      readOnly.of([EditorState.readOnly.of(!!props.readonly), EditorView.editable.of(!props.readonly)]),
      EditorView.updateListener.of((update) => {
        if (update.docChanged) emit('update:modelValue', update.state.doc.toString())
      }),
    ],
  })
})

// Changes from outside (Format, Generate, a newly selected sample)
watch(
  () => props.modelValue,
  (text) => {
    if (text !== view.state.doc.toString())
      view.dispatch({ changes: { from: 0, to: view.state.doc.length, insert: text } })
  },
)

watch(
  () => props.readonly,
  (value) =>
    view.dispatch({ effects: readOnly.reconfigure([EditorState.readOnly.of(!!value), EditorView.editable.of(!value)]) }),
)

onBeforeUnmount(() => view.destroy())
</script>

<template>
  <div ref="host" class="min-h-0 overflow-hidden" />
</template>
