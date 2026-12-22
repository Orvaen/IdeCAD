#pragma once

#include "model/scene.h"
#include "render/sheet_export.h"
#include "ui/iso_sheet.h"

// The assembly sheets of the structural steel of a model ("fiche
// d'assemblage"), as a workshop reads them: a general view with the list of
// material and its weights, the elevation and the plan with their chains of
// dimensions and the marks of the parts, a section at each line of columns,
// then every part on its own with its sizes. The text of the sheets is in
// French, like the isometrics.
//
// The views are worked out once, here; the pages only draw them again.
// Returns a document without pages when the model has no steel.
//
// Which side the views look from is chosen here, and can be chosen again:
// the document lists these choices as its options, in the order of the
// members of AssemblyViews.
struct AssemblyViews {
    // The side the elevation is seen from: 0 the one worked out (the long
    // side of the assembly across the sheet), then 1 front (looking along
    // +Y), 2 right (along -X), 3 back (along -Y), 4 left (along +X). The
    // plan and the sections turn with it.
    int elevation = 0;
    // The corner the isometric view is seen from: 0 south-west, 1 south-east,
    // 2 north-east, 3 north-west.
    int corner = 0;
};

SheetDocument BuildAssemblySheets(const Scene& scene, const IsoSheetInfo& info,
                                  const AssemblyViews& views = {});
