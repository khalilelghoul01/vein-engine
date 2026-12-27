/* Trees of boxes over triangles and over objects, for following rays through a scene in a compute shader. Plain C, no graphics calls. */
#ifndef BLOOD_TRACE_H
#define BLOOD_TRACE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

/* Two boxes and what is in them: `n` > 0 things from `at` on, or with `n` = 0 the node `at`. An unused half has a box out of reach. As in trace.metal. */
typedef struct { float low0[3]; uint32_t at0; float high0[3]; uint32_t n0; float low1[3]; uint32_t at1; float high1[3]; uint32_t n1; } TreeNode;
/* One corner and two edges. color: 8 bits each as square roots, the last: 1 for two-sided, 2 for what glows or belongs to a lamp, 4 for a cloud of leaves, see in_cloud. glow: three numbers with one exponent. */
typedef struct { float a[3]; uint32_t color; float u[3]; uint32_t glow; float v[3]; uint32_t unused; } TreeTriangle;

typedef struct { TreeNode *nodes; uint32_t nodes_n; TreeTriangle *triangles; uint32_t triangles_n; float low[3], high[3]; bool clouds; } Tree;

/* Builds over `n` boxes (low 3, high 3 numbers each). `order` gets the things in the order the leaves name them. `nodes` needs room for max(n, 1). Returns the nodes made, 0 without memory. */
uint32_t tree_build(const float *boxes, uint32_t n, uint32_t leaf, uint32_t *order, TreeNode *nodes);

/* The same tree for things that moved: only its boxes change. Right for any boxes, but after a while rays pass through more of it than they had to: `tree_worth` says how much. */
void tree_refit(const float *boxes, const uint32_t *order, TreeNode *nodes, uint32_t nodes_n);
/* How many boxes a ray through all of it meets, on average: their surfaces against that of the whole. */
float tree_worth(const TreeNode *nodes, uint32_t nodes_n);

/* From vertices of 12 numbers. `looks`: colour and glow for each triangle, two numbers; a triangle with `skip` in the first is left out.
   A model with many more than `most` triangles is made coarser first. */
enum { TREE_SKIP = 0xffffffffu, TREE_CLOUD = 1u << 26 };
bool tree_of_mesh(Tree *t, const float *vertices, uint32_t vertices_n, const uint32_t *indices, uint32_t indices_n, const uint32_t *looks, uint32_t most);
void tree_free(Tree *t);

uint32_t tree_glow(float r, float g, float b);
#endif
