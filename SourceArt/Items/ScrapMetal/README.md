# Scrap metal

Authored in Blender 5.1.2. Runtime FBX: 510 triangles, 257 geometric vertices,
one material, dimensions 18.8 x 11.1 x 3.15 cm. Detailed bevels and bolt threads
are baked into the 1024px normal map. The normal source is OpenGL; the Unreal
texture uses Flip Green Channel to convert it. The icon has transparency.

Unreal assets:
- Mesh/material/textures: `/Game/PADO/Item/Mesh/Material/ScrapMetal`
- Definition: `/Game/PADO/Item/Definition/Material/DA_Item_Material_ScrapMetal`
- ItemId: `Item.Id.Material.ScrapMetal`
- Name: 금속 조각; stack limit: 20; unit weight: 0.3 kg (Items.csv).

`Scripts/ImportScrapMetal.py` creates the assets and refuses to overwrite existing
ones. `Scripts/VerifyScrapMetal.py` reloads them, checks references and primary
asset registration, and validates definitions and duplicate ItemIds. Run through
the project's Unreal Python commandlet. Import and verification use NullRHI and
do not constitute an in-game visual or pickup playtest.

The generation script, high-detail bake workflow, and multi-view evidence are in
`Saved/ArtTests/MetalScrap/`; these durable sources support reimport independently
of that temporary output folder. Regeneration requires that workflow.
