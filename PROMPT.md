# Prompt to separate IDL

I want you to split the provided OpenDDS IDL file into multiple separate `.idl` files.

Follow these rules strictly:

1. **One Topic Per File**
   - Each generated `.idl` file must contain exactly one `@topic` struct.
   - Every `@topic` struct must be renamed to `Message`, regardless of its original name.

2. **Module Naming**
   - Each `.idl` file must have exactly one module.
   - The module name must match the filename (without the `.idl` extension).

3. **Preserve Data Structures**
   - Preserve all original struct fields, field names, field types, and `@key` annotations.
   - Preserve all enum definitions and their values.
   - Preserve field ordering.
   - Do not modify data types or enum values.

4. **Dependencies**
   - Include all enum definitions and other required type definitions in the appropriate module.
   - Avoid unnecessary dependencies between generated IDL files.
   - Do not duplicate definitions unnecessarily.

5. **Output Format**
   - Provide the complete contents of every generated `.idl` file.
   - Clearly identify each filename before its corresponding code block.
   - Also provide a summary of the generated file structure.

6. **Important Constraints**
   - Do not omit any original `@topic` struct.
   - Do not combine multiple topics into one file.
   - Do not introduce additional topics.
   - Ensure that every generated file is independently understandable and follows valid OpenDDS IDL syntax.
   - Do not change the original data semantics.

Here is the IDL file to split:

```idl
[PASTE YOUR IDL HERE]
```

