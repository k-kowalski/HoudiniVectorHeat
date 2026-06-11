#include <SOP/SOP_Node.h>

#include <GA/GA_GBMacros.h>
#include <GA/GA_Handle.h>
#include <GA/GA_Primitive.h>
#include <GU/GU_Detail.h>
#include <OP/OP_AutoLockInputs.h>
#include <OP/OP_Operator.h>
#include <OP/OP_OperatorTable.h>
#include <PRM/PRM_Include.h>
#include <PRM/PRM_TemplateBuilder.h>
#include <UT/UT_DSOVersion.h>
#include <UT/UT_Interrupt.h>
#include <UT/UT_String.h>
#include <UT/UT_StringHolder.h>

#define EIGEN_DONT_VECTORIZE 1
#define EIGEN_DISABLE_UNALIGNED_ARRAY_ASSERT 1
#include <Eigen/Dense>

#include "geometrycentral/surface/manifold_surface_mesh.h"
#include "geometrycentral/surface/surface_mesh_factories.h"
#include "geometrycentral/surface/vector_heat_method.h"
#include "geometrycentral/utilities/vector2.h"
#include "geometrycentral/utilities/vector3.h"

#include <exception>
#include <limits>
#include <memory>
#include <tuple>
#include <vector>

using namespace geometrycentral;
using namespace geometrycentral::surface;

namespace HDK_VectorHeat {

class SOP_HoudiniVectorHeat : public SOP_Node
{
public:
    static const UT_StringHolder theSOPTypeName;

    static OP_Node *myConstructor(OP_Network *net, const char *name, OP_Operator *op)
    {
        return new SOP_HoudiniVectorHeat(net, name, op);
    }

    static PRM_Template *buildTemplates();

    const char *inputLabel(unsigned) const override
    {
        return "Triangulated Mesh";
    }

protected:
    SOP_HoudiniVectorHeat(OP_Network *net, const char *name, OP_Operator *op)
        : SOP_Node(net, name, op)
    {
    }

    ~SOP_HoudiniVectorHeat() override = default;

    OP_ERROR cookMySop(OP_Context &context) override;

private:
    void SOURCE_ATTRIB(UT_String &value, fpreal t)
    {
        evalString(value, "sourceattrib", 0, t);
    }

    void DEST_ATTRIB(UT_String &value, fpreal t)
    {
        evalString(value, "destattrib", 0, t);
    }

};

const UT_StringHolder SOP_HoudiniVectorHeat::theSOPTypeName("hvh_vectorheat");

static const char *theDsFile = R"THEDSFILE(
{
    name        parameters
    parm {
        name    "sourceattrib"
        label   "Source Vector Attribute"
        type    string
        default { "V" }
    }
    parm {
        name    "destattrib"
        label   "Output Vector Attribute"
        type    string
        default { "result" }
    }
}
)THEDSFILE";

PRM_Template *
SOP_HoudiniVectorHeat::buildTemplates()
{
    static PRM_TemplateBuilder templ(UT_StringHolder("SOP_HoudiniVectorHeat.C"), theDsFile);
    return templ.templates();
}

OP_ERROR
SOP_HoudiniVectorHeat::cookMySop(OP_Context &context)
{
    OP_AutoLockInputs inputs(this);
    if (inputs.lock(context) >= UT_ERROR_ABORT)
        return error();

    if (duplicateSource(0, context) >= UT_ERROR_ABORT)
        return error();

    const fpreal now = context.getTime();

    UT_String source_attrib_name;
    UT_String dest_attrib_name;
    SOURCE_ATTRIB(source_attrib_name, now);
    DEST_ATTRIB(dest_attrib_name, now);

    if (!source_attrib_name.isstring())
    {
        addError(SOP_MESSAGE, "Source Vector Attribute cannot be empty.");
        return error();
    }

    if (!dest_attrib_name.isstring())
    {
        addError(SOP_MESSAGE, "Output Vector Attribute cannot be empty.");
        return error();
    }

    const exint point_count = gdp->getNumPoints();
    const exint primitive_count = gdp->getNumPrimitives();

    if (point_count <= 0 || primitive_count <= 0)
    {
        addError(SOP_MESSAGE, "Input must contain points and polygon triangles.");
        return error();
    }

    if (point_count > std::numeric_limits<int>::max() ||
        primitive_count > std::numeric_limits<int>::max())
    {
        addError(SOP_MESSAGE, "Input mesh is too large for this build.");
        return error();
    }

    GA_ROHandleV3 source_handle(gdp, GA_ATTRIB_POINT, source_attrib_name);
    if (!source_handle.isValid())
    {
        UT_String msg;
        msg.sprintf("Point vector attribute '%s' is required.", source_attrib_name.buffer());
        addError(SOP_MESSAGE, msg);
        return error();
    }

    GA_Attribute *dest_attrib = gdp->findFloatTuple(GA_ATTRIB_POINT, dest_attrib_name, 3, 3);
    if (!dest_attrib)
    {
        if (gdp->findAttribute(GA_ATTRIB_POINT, dest_attrib_name))
        {
            UT_String msg;
            msg.sprintf("Output attribute '%s' exists but is not a float3 point attribute.",
                        dest_attrib_name.buffer());
            addError(SOP_MESSAGE, msg);
            return error();
        }

        dest_attrib = gdp->addFloatTuple(GA_ATTRIB_POINT, dest_attrib_name, 3);
        if (!dest_attrib)
        {
            UT_String msg;
            msg.sprintf("Could not create output point attribute '%s'.",
                        dest_attrib_name.buffer());
            addError(SOP_MESSAGE, msg);
            return error();
        }
        dest_attrib->setTypeInfo(GA_TYPE_VECTOR);
    }

    GA_RWHandleV3 dest_handle(dest_attrib);
    if (!dest_handle.isValid())
    {
        UT_String msg;
        msg.sprintf("Could not bind output point attribute '%s'.", dest_attrib_name.buffer());
        addError(SOP_MESSAGE, msg);
        return error();
    }

    UT_Array<const GA_Primitive *> triangle_prims;
    gdp->getPrimitivesOfType(GA_PRIMPOLY, triangle_prims);

    if (triangle_prims.size() != primitive_count)
    {
        addError(SOP_MESSAGE, "Only polygon triangle meshes are supported.");
        return error();
    }

    const exint triangle_count = triangle_prims.size();
    if (triangle_count <= 0)
    {
        addError(SOP_MESSAGE, "Input must contain at least one triangle.");
        return error();
    }

    Eigen::Matrix<double, Eigen::Dynamic, 3> positions(point_count, 3);
    Eigen::Matrix<int, Eigen::Dynamic, 3> faces(triangle_count, 3);
    const size_t point_count_size = static_cast<size_t>(point_count);
    const UT_Vector3F zero_vector(0, 0, 0);
    std::vector<GA_Offset> point_offsets(point_count_size, GA_INVALID_OFFSET);
    std::vector<UT_Vector3F> source_vectors(point_count_size, zero_vector);

    GA_Offset ptoff;
    GA_FOR_ALL_PTOFF(gdp, ptoff)
    {
        const GA_Index houdini_point_index = gdp->pointIndex(ptoff);
        const exint row = static_cast<exint>(houdini_point_index);
        if (row < 0 || row >= point_count)
        {
            addError(SOP_MESSAGE, "Unexpected point index while converting Houdini geometry.");
            return error();
        }
        const size_t row_index = static_cast<size_t>(row);

        const UT_Vector3 pos = gdp->getPos3(ptoff);
        positions(row, 0) = pos.x();
        positions(row, 1) = pos.y();
        positions(row, 2) = pos.z();

        point_offsets[row_index] = ptoff;
        source_vectors[row_index] = source_handle.get(ptoff);
    }

    for (exint i = 0; i < triangle_count; ++i)
    {
        const GA_Primitive *prim = triangle_prims(i);
        if (prim->getPointRange(false).getEntries() != 3)
        {
            addError(SOP_MESSAGE, "Input mesh must be triangulated before Vector Heat Transport.");
            return error();
        }

        for (int j = 0; j < 3; ++j)
        {
            const GA_Index point_index = prim->getPointIndex(j);
            if (point_index < 0 || point_index >= point_count)
            {
                addError(SOP_MESSAGE, "Triangle references an invalid point index.");
                return error();
            }
            const int face_point_index = static_cast<int>(point_index);
            faces(i, j) = face_point_index;
        }
    }

    UT_AutoInterrupt boss("Vector Heat Transport");
    if (boss.wasInterrupted())
        return error();

    std::unique_ptr<ManifoldSurfaceMesh> mesh;
    std::unique_ptr<VertexPositionGeometry> geometry;

    try
    {
        std::tie(mesh, geometry) = makeManifoldSurfaceMeshAndGeometry(positions, faces);
        geometry->requireVertexTangentBasis();
    }
    catch (const std::exception &e)
    {
        UT_String msg;
        msg.sprintf("geometry-central could not build the mesh: %s", e.what());
        addError(SOP_MESSAGE, msg);
        return error();
    }
    catch (...)
    {
        addError(SOP_MESSAGE, "geometry-central could not build the mesh.");
        return error();
    }

    std::vector<std::tuple<Vertex, Vector2>> seed_vectors;
    seed_vectors.reserve(point_count_size);

    for (Vertex v : mesh->vertices())
    {
        if (boss.wasInterrupted())
            return error();

        const size_t vertex_index = v.getIndex();
        const UT_Vector3F src = source_vectors[vertex_index];
        const double x = src.x();
        const double y = src.y();
        const double z = src.z();

        if (x == 0.0 && y == 0.0 && z == 0.0)
        {
            continue;
        }

        const Vector3 basis_x = geometry->vertexTangentBasis[v][0];
        const Vector3 basis_y = geometry->vertexTangentBasis[v][1];

        seed_vectors.push_back({
            v,
            Vector2{
                basis_x.x * x + basis_x.y * y + basis_x.z * z,
                basis_y.x * x + basis_y.y * y + basis_y.z * z
            }
        });
    }

    if (seed_vectors.empty())
    {
        addWarning(SOP_MESSAGE, "No nonzero source vectors found; output was set to zero.");
        GA_FOR_ALL_PTOFF(gdp, ptoff)
        {
            dest_handle.set(ptoff, UT_Vector3F(0, 0, 0));
        }
        return error();
    }

    VertexData<Vector2> transported(*mesh);

    try
    {
        VectorHeatMethodSolver solver(*geometry);
        transported = solver.transportTangentVectors(seed_vectors);
    }
    catch (const std::exception &e)
    {
        UT_String msg;
        msg.sprintf("Vector heat transport failed: %s", e.what());
        addError(SOP_MESSAGE, msg);
        return error();
    }
    catch (...)
    {
        addError(SOP_MESSAGE, "Vector heat transport failed.");
        return error();
    }

    for (Vertex v : mesh->vertices())
    {
        if (boss.wasInterrupted())
            return error();

        const Vector2 tangent = transported[v];
        const Vector3 basis_x = geometry->vertexTangentBasis[v][0];
        const Vector3 basis_y = geometry->vertexTangentBasis[v][1];
        const Vector3 world = basis_x * tangent.x + basis_y * tangent.y;

        const size_t vertex_index = v.getIndex();
        const GA_Offset dst = point_offsets[vertex_index];
        if (dst != GA_INVALID_OFFSET)
        {
            const double world_x_double = world.x;
            const double world_y_double = world.y;
            const double world_z_double = world.z;
            const fpreal32 world_x = static_cast<fpreal32>(world_x_double);
            const fpreal32 world_y = static_cast<fpreal32>(world_y_double);
            const fpreal32 world_z = static_cast<fpreal32>(world_z_double);
            const UT_Vector3F output_vector(world_x, world_y, world_z);
            dest_handle.set(dst, output_vector);
        }
    }

    return error();
}

} // namespace HDK_VectorHeat

using namespace HDK_VectorHeat;

void
newSopOperator(OP_OperatorTable *table)
{
    table->addOperator(new OP_Operator(
        SOP_HoudiniVectorHeat::theSOPTypeName,
        "Vector Heat Transport",
        SOP_HoudiniVectorHeat::myConstructor,
        SOP_HoudiniVectorHeat::buildTemplates(),
        1,
        1,
        nullptr,
        0));
}
