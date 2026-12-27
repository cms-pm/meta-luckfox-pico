// rknn-smoketest: classify one 224x224 JPEG with an RKNN mobilenet model on the RV1106 NPU through librknnmrt's
// zero-copy API, as rknpu2's RV1106 rknn_mobilenet_demo does, but in C. Prints versions, tensor attributes, per-run time
// and the top 5 (class index, score). SPDX-License-Identifier: MIT
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rknn_api.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#include "stb/stb_image.h"

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static unsigned char *slurp(const char *path, int *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc(n);
    if (b && fread(b, 1, n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    *size = (int)n;
    return b;
}

static void show(const char *what, const rknn_tensor_attr *a)
{
    printf("%s: n_dims=%u dims=[%u,%u,%u,%u] n_elems=%u size=%u w_stride=%u size_with_stride=%u fmt=%s type=%s zp=%d scale=%f\n",
           what, a->n_dims, a->dims[0], a->dims[1], a->dims[2], a->dims[3], a->n_elems, a->size, a->w_stride,
           a->size_with_stride, get_format_string(a->fmt), get_type_string(a->type), a->zp, a->scale);
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: %s model.rknn image.jpg [loops]\n", argv[0]); return 2; }
    int loops = argc > 3 ? atoi(argv[3]) : 1;

    int msize = 0;
    unsigned char *model = slurp(argv[1], &msize);
    if (!model) { fprintf(stderr, "cannot read %s\n", argv[1]); return 1; }

    rknn_context ctx = 0;
    double t0 = now_ms();
    int ret = rknn_init(&ctx, model, msize, 0, NULL);
    if (ret < 0) { fprintf(stderr, "rknn_init: %d\n", ret); return 1; }
    printf("rknn_init: %.1f ms\n", now_ms() - t0);

    rknn_sdk_version ver;
    if (rknn_query(ctx, RKNN_QUERY_SDK_VERSION, &ver, sizeof ver) == RKNN_SUCC)
        printf("api %s, driver %s\n", ver.api_version, ver.drv_version);

    rknn_input_output_num io;
    ret = rknn_query(ctx, RKNN_QUERY_IN_OUT_NUM, &io, sizeof io);
    if (ret != RKNN_SUCC || io.n_input != 1 || io.n_output != 1) {
        fprintf(stderr, "expected 1 input and 1 output (ret %d)\n", ret);
        return 1;
    }

    rknn_tensor_attr in = {0}, out = {0}, orig_out = {0};
    in.index = 0;
    rknn_query(ctx, RKNN_QUERY_NATIVE_INPUT_ATTR, &in, sizeof in);
    out.index = 0;
    rknn_query(ctx, RKNN_QUERY_NATIVE_NHWC_OUTPUT_ATTR, &out, sizeof out);
    orig_out.index = 0;
    rknn_query(ctx, RKNN_QUERY_OUTPUT_ATTR, &orig_out, sizeof orig_out);
    show("input", &in);
    show("output", &out);
    show("output(orig)", &orig_out);

    int w = 0, h = 0, c = 0;
    unsigned char *img = stbi_load(argv[2], &w, &h, &c, 3);
    if (!img) { fprintf(stderr, "cannot decode %s\n", argv[2]); return 1; }
    int H = in.dims[1], W = in.dims[2], C = in.dims[3];
    if (w != W || h != H || C != 3) { fprintf(stderr, "image %dx%dx3, model wants %dx%dx%d\n", w, h, W, H, C); return 1; }

    // uint8 NHWC in: the runtime folds the model's mean/std and quantisation into the NPU (as the demo).
    in.type = RKNN_TENSOR_UINT8;
    in.fmt = RKNN_TENSOR_NHWC;
    rknn_tensor_mem *in_mem = rknn_create_mem(ctx, in.size_with_stride);
    rknn_tensor_mem *out_mem = rknn_create_mem(ctx, out.size_with_stride);
    if (!in_mem || !out_mem) { fprintf(stderr, "rknn_create_mem failed\n"); return 1; }
    int stride = in.w_stride ? (int)in.w_stride : W;
    for (int y = 0; y < H; y++)
        memcpy((uint8_t *)in_mem->virt_addr + (size_t)y * stride * C, img + (size_t)y * W * C, (size_t)W * C);
    if ((ret = rknn_set_io_mem(ctx, in_mem, &in)) < 0) { fprintf(stderr, "set input mem: %d\n", ret); return 1; }
    if ((ret = rknn_set_io_mem(ctx, out_mem, &out)) < 0) { fprintf(stderr, "set output mem: %d\n", ret); return 1; }

    for (int i = 0; i < loops; i++) {
        t0 = now_ms();
        if ((ret = rknn_run(ctx, NULL)) < 0) { fprintf(stderr, "rknn_run: %d\n", ret); return 1; }
        printf("run %d: %.2f ms\n", i, now_ms() - t0);
    }

    if (out.type != RKNN_TENSOR_INT8) { fprintf(stderr, "output type %s not handled\n", get_type_string(out.type)); return 1; }
    // A classifier's output is [1, N] (or [1, N, 1, 1]): the NHWC layout is then the same as NCHW.
    uint32_t n = orig_out.n_elems;
    const int8_t *q = (const int8_t *)out_mem->virt_addr;
    int top[5] = {-1, -1, -1, -1, -1};
    for (int k = 0; k < 5; k++)
        for (uint32_t i = 0; i < n; i++) {
            int taken = 0;
            for (int j = 0; j < k; j++) taken |= top[j] == (int)i;
            if (!taken && (top[k] < 0 || q[i] > q[top[k]])) top[k] = (int)i;
        }
    printf("classes %u\n", n);
    for (int k = 0; k < 5; k++)
        printf("top%d %d %f\n", k + 1, top[k], (q[top[k]] - out.zp) * out.scale);

    rknn_destroy_mem(ctx, in_mem);
    rknn_destroy_mem(ctx, out_mem);
    rknn_destroy(ctx);
    stbi_image_free(img);
    free(model);
    return 0;
}
