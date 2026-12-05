// JSON helpers that keep number text as is (int64, 0.0), like rapidjson in the GUI.

// A number from a sample, stored as its original text
export class RawNumber {
  constructor(public text: string) {}
}

export function parseSamples(text: string): unknown[] {
  // The reviver's third argument (context.source) holds the number's original text
  const reviver = (_key: string, value: unknown, context?: { source?: string }) =>
    typeof value === 'number' ? new RawNumber(context?.source ?? String(value)) : value
  try {
    const parsed = JSON.parse(text, reviver as (key: string, value: unknown) => unknown)
    return Array.isArray(parsed) ? parsed : []
  } catch {
    return []
  }
}

// Re-indents with 4 spaces without changing the content. Returns null if the JSON is invalid.
export function formatJson(text: string): string | null {
  try {
    JSON.parse(text)
  } catch {
    return null
  }

  const pad = (depth: number) => '    '.repeat(depth)
  let out = ''
  let depth = 0
  let inString = false
  for (let i = 0; i < text.length; i++) {
    const c = text[i]
    if (inString) {
      out += c
      if (c === '\\') out += text[++i]
      else if (c === '"') inString = false
    } else if (c === '"') {
      inString = true
      out += c
    } else if (c === '{' || c === '[') {
      const close = c === '{' ? '}' : ']'
      let j = i + 1
      while (/\s/.test(text[j])) j++
      if (text[j] === close) {
        out += c + close // an empty container stays on one line
        i = j
      } else {
        out += c + '\n' + pad(++depth)
      }
    } else if (c === '}' || c === ']') {
      out += '\n' + pad(--depth) + c
    } else if (c === ',') {
      out += ',\n' + pad(depth)
    } else if (c === ':') {
      out += ': '
    } else if (!/\s/.test(c)) {
      out += c
    }
  }
  return out
}

export interface MonitorRow {
  name: string
  type: string
  value: string
}

// Same as flatten_json in src/ui.cpp: one row per value, names use dots and [i]
export function flattenJson(value: unknown, name = '', rows: MonitorRow[] = []): MonitorRow[] {
  if (value instanceof RawNumber) {
    rows.push({ name, type: 'number', value: value.text })
  } else if (Array.isArray(value)) {
    if (value.length === 0) rows.push({ name, type: 'array', value: '[]' })
    value.forEach((item, i) => flattenJson(item, `${name}[${i}]`, rows))
  } else if (value !== null && typeof value === 'object') {
    const entries = Object.entries(value)
    if (entries.length === 0 && name) rows.push({ name, type: 'object', value: '{}' })
    for (const [key, member] of entries) flattenJson(member, name ? `${name}.${key}` : key, rows)
  } else if (typeof value === 'string') {
    rows.push({ name, type: 'string', value })
  } else {
    rows.push({ name, type: typeof value === 'boolean' ? 'bool' : 'null', value: String(value) })
  }
  return rows
}
