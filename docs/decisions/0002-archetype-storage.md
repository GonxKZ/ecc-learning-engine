# 2. One table for each archetype, and pointers that last until the next change

Accepted on 28 December 2026.

## Context

The registry had tables for each archetype, but adding a component did not move the entity to its new table, and removing one did nothing. To find an entity it went through all those of its archetype, so reading one component took longer the more entities there were. The tables grew in blocks that the queries read as if they were components, and creating entities inside a loop left it reading freed memory.

Those are errors, but behind some of them there was a question without an answer: what a program can keep, and for how long. A pointer to a component is what makes an ECS fast, and it is also what breaks when a table moves.

## Decision

**The components are in one table for each archetype**, with one array for each type and the entities in the same order. The last row fills the place of the one that leaves, so the arrays never have holes and a loop goes through them in order.

**A directory says where each entity is.** Its position is the index of the ID, and it has the generation, the table and the row. Finding an entity is one read. Each registry has its own directory, and gives out its own IDs.

**A pointer to a component is valid until the structure changes**, that is, until an entity is created or destroyed or its types of component change, in any table. The rule is stricter than what the tables do, because an entity that is created does not always move the others. But a rule with exceptions that depend on how full a table is would be learned by breaking it.

**The structure cannot change inside a loop.** The functions that change it throw `std::logic_error` and leave everything as it was. An iterator belongs to the program and the registry does not know about it, so there it is the iterator that throws after a change.

**A change happens or it does not.** Everything that can fail, which is asking for memory, goes before the first change.

**The memory of the entities and their components comes from one `std::pmr::memory_resource`**, which the program can choose.

**A component is copied as bytes**, and `Component` rejects the types that need something else.

## What was discarded

- **One sparse set for each type of component**, as in EnTT. Adding and removing is cheaper, because the other components do not move. But a loop over two types has to look in the second set for each entity of the first, and what this engine wants to show is what happens when the data are next to each other.
- **Chunks of a fixed size**, as in Unity or in the previous code. The components do not move when the table grows, but the rule for pointers would be the same, because the last row still fills the holes. Each loop becomes two, and a component larger than a chunk needs another way. The previous code closed the program with those of more than 16 KB.
- **Keeping the changes made inside a loop and applying them at the end.** It is comfortable, but `create_entity()` would have to return an ID of an entity that does not have its components yet, and `get_component()` would have to say something about a component that will arrive later. The program can keep a vector of entities and do the same in view of everyone. If the scheduler needs it to run systems in parallel, it can be added without changing this.
- **Allowing changes in a loop when they do not move anything.** The same loop would work with 4 entities and fail with 20,000.
- **An arena and a pool for the registry.** The previous one reserved both, wrote messages about them and used neither. The arrays double their size, and an arena does not give back the memory of the blocks that they leave.
- **Remembering the result of the queries.** Looking at the signature of a table is a few operations on 256 bits, and there are as many tables as different sets of components. If a measurement shows that it matters, it can be done with `structure_version()`.
- **Moving a registry.** Queries, systems and the tables keep its address. A `std::unique_ptr<Registry>` can be moved.

## Consequences

- Adding or removing a component costs more the more components the entity has. What changes in every frame should be a value and not a component that comes and goes.
- `std::string` and `std::vector` cannot be inside a component.
- A program can use up to 256 types of component. More need a larger signature, and every query compares it.
- An archetype that has been used stays, although it has no entities, until `clear()`. A program that makes many different combinations has many tables, and every query looks at all of them.
- The tables keep their memory when entities are destroyed. `clear()` gives it back.
