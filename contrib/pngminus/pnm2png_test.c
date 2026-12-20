/*
 * pnm2png_test.c --- checks for pnm2png sample conversion
 *
 * This software is released under the MIT license. For conditions of
 * distribution and use, see the LICENSE file part of this package.
 */

#include <errno.h>
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int failures;

static void
check (int cond, const char *name)
{
  if (!cond)
  {
    fprintf (stderr, "FAIL: %s\n", name);
    failures++;
  }
}

static int
write_file (const char *path, const void *data, size_t size)
{
  FILE *fp;
  size_t n;

  fp = fopen (path, "wb");
  if (fp == NULL)
    return -1;

  n = fwrite (data, 1, size, fp);
  if (fclose (fp) != 0 || n != size)
    return -1;

  return 0;
}

static int
run_converter (const char *bin, const char *in_path, const char *out_path,
    int interlace)
{
  pid_t pid;
  int status;

  pid = fork ();
  if (pid < 0)
    return -1;

  if (pid == 0)
  {
    if (interlace)
      execl (bin, bin, "-i", in_path, out_path, (char *) NULL);
    else
      execl (bin, bin, in_path, out_path, (char *) NULL);
    _exit (127);
  }

  if (waitpid (pid, &status, 0) < 0)
    return -1;

  if (!WIFEXITED (status) || WEXITSTATUS (status) != 0)
    return -1;

  return 0;
}

/* Read the image after expanding gray 1/2/4-bit samples to 8 bits. */
static int
read_samples (const char *path, png_byte *samples, size_t capacity,
    size_t *sample_count, int *color_type, int *bit_depth)
{
  FILE *fp;
  png_struct *png_ptr;
  png_info *info_ptr;
  png_uint_32 width;
  png_uint_32 height;
  png_byte **rows;
  int channels;
  png_uint_32 y;
  size_t row_bytes;
  size_t need;

  fp = fopen (path, "rb");
  if (fp == NULL)
    return -1;

  png_ptr = png_create_read_struct (png_get_libpng_ver (NULL), NULL, NULL, NULL);
  if (png_ptr == NULL)
  {
    fclose (fp);
    return -1;
  }

  info_ptr = png_create_info_struct (png_ptr);
  if (info_ptr == NULL || setjmp (png_jmpbuf (png_ptr)))
  {
    png_destroy_read_struct (&png_ptr, info_ptr != NULL ? &info_ptr : NULL, NULL);
    fclose (fp);
    return -1;
  }

  png_init_io (png_ptr, fp);
  png_set_expand_gray_1_2_4_to_8 (png_ptr);
  png_read_png (png_ptr, info_ptr, PNG_TRANSFORM_IDENTITY, NULL);

  width = png_get_image_width (png_ptr, info_ptr);
  height = png_get_image_height (png_ptr, info_ptr);
  *color_type = png_get_color_type (png_ptr, info_ptr);
  *bit_depth = png_get_bit_depth (png_ptr, info_ptr);
  channels = png_get_channels (png_ptr, info_ptr);
  row_bytes = png_get_rowbytes (png_ptr, info_ptr);
  need = (size_t) height * row_bytes;

  if (channels <= 0 || need > capacity || width == 0 || height == 0)
  {
    png_destroy_read_struct (&png_ptr, &info_ptr, NULL);
    fclose (fp);
    return -1;
  }

  rows = png_get_rows (png_ptr, info_ptr);
  for (y = 0; y < height; y++)
    memcpy (samples + (size_t) y * row_bytes, rows[y], row_bytes);

  *sample_count = need;
  png_destroy_read_struct (&png_ptr, &info_ptr, NULL);
  fclose (fp);
  return 0;
}

static void
convert_and_check (const char *bin, const char *dir, const char *name,
    const void *pnm, size_t pnm_size, int interlace,
    int expect_color, int expect_depth, const png_byte *expect, size_t expect_n)
{
  char in_path[512];
  char out_path[512];
  png_byte got[256];
  size_t got_n = 0;
  int color_type = -1;
  int bit_depth = -1;
  int ok;

  if (snprintf (in_path, sizeof in_path, "%s/%s.pnm", dir, name) >= (int) sizeof in_path ||
      snprintf (out_path, sizeof out_path, "%s/%s.png", dir, name) >= (int) sizeof out_path)
  {
    check (0, name);
    return;
  }

  ok = write_file (in_path, pnm, pnm_size) == 0 &&
      run_converter (bin, in_path, out_path, interlace) == 0 &&
      read_samples (out_path, got, sizeof got, &got_n, &color_type, &bit_depth) == 0 &&
      color_type == expect_color &&
      bit_depth == expect_depth &&
      got_n == expect_n &&
      memcmp (got, expect, expect_n) == 0;

  if (!ok)
  {
    size_t i;

    fprintf (stderr, "FAIL: %s color=%d depth=%d bytes=%u\n",
        name, color_type, bit_depth, (unsigned) got_n);
    fprintf (stderr, "  got:");
    for (i = 0; i < got_n && i < sizeof got; i++)
      fprintf (stderr, " %02x", got[i]);
    fprintf (stderr, "\n");
    failures++;
  }
}

int
main (int argc, char **argv)
{
  char dir_template[] = "/tmp/pnm2png-test-XXXXXX";
  char *dir;
  const char *bin;
  static const png_byte p4_8x1[] = { 'P', '4', '\n', '8', ' ', '1', '\n', 0xAA };
  static const png_byte p4_expect[] = { 0, 255, 0, 255, 0, 255, 0, 255 };
  static const unsigned char p4_3x2[] = {
    'P', '4', '\n', '3', ' ', '2', '\n', 0xE0, 0xA0
  };
  static const png_byte p4_3x2_expect[] = {
    0, 0, 0,
    0, 255, 0
  };
  static const char p2_4bit[] = "P2\n4 1\n15\n10 3 1 0\n";
  static const png_byte p2_4bit_expect[] = { 0xAA, 0x33, 0x11, 0x00 };
  static const unsigned char p5_4bit[] = {
    'P', '5', '\n', '4', ' ', '1', '\n', '1', '5', '\n', 0x0A, 0x03, 0x01, 0x00
  };
  static const char p2_2bit[] = "P2\n4 1\n3\n0 1 2 3\n";
  static const png_byte p2_2bit_expect[] = { 0x00, 0x55, 0xAA, 0xFF };
  static const char p2_1bit[] = "P2\n8 1\n1\n0 1 0 1 1 0 1 0\n";
  static const png_byte p2_1bit_expect[] = {
    0, 255, 0, 255, 255, 0, 255, 0
  };
  static const char p1[] = "P1\n8 1\n0 1 0 1 1 0 1 0\n";
  static const png_byte p1_expect[] = {
    255, 0, 255, 0, 0, 255, 0, 255
  };
  static const char p1_3[] = "P1\n3 1\n1 0 1\n";
  static const png_byte p1_3_expect[] = { 0, 255, 0 };
  static const char p3[] = "P3\n2 1\n15\n10 3 1  0 15 8\n";
  static const png_byte p3_expect[] = {
    0xAA, 0x33, 0x11, 0x00, 0xFF, 0x88
  };
  static const unsigned char p6[] = {
    'P', '6', '\n', '1', ' ', '1', '\n', '2', '5', '5', '\n', 0x01, 0x02, 0x03
  };
  static const png_byte p6_expect[] = { 0x01, 0x02, 0x03 };
  static const unsigned char p5_8[] = {
    'P', '5', '\n', '2', ' ', '1', '\n', '2', '5', '5', '\n', 0x10, 0x20
  };
  static const png_byte p5_8_expect[] = { 0x10, 0x20 };
  static const char p2_8[] = "P2\n2 1\n255\n16 32\n";
  static const unsigned char p5_16[] = {
    'P', '5', '\n', '1', ' ', '1', '\n', '6', '5', '5', '3', '5', '\n', 0x12, 0x34
  };
  static const png_byte p5_16_expect[] = { 0x12, 0x34 };
  static const char p2_16[] = "P2\n1 1\n65535\n4660\n";
  static const char p2_alpha[] = "P2\n1 1\n15\n10\n";
  static const char alpha_pgm[] = "P2\n1 1\n15\n3\n";
  static const png_byte alpha_expect[] = { 0xAA, 0x33 };
  char alpha_png[512];
  char color_pnm[512];
  char alpha_pnm[512];
  png_byte got[16];
  size_t got_n = 0;
  int color_type = -1;
  int bit_depth = -1;

  if (argc != 2)
  {
    fprintf (stderr, "usage: %s /path/to/pnm2png\n", argv[0]);
    return 2;
  }

  bin = argv[1];
  dir = mkdtemp (dir_template);
  if (dir == NULL)
  {
    perror ("mkdtemp");
    return 1;
  }

  convert_and_check (bin, dir, "p4-8x1", p4_8x1, sizeof p4_8x1, 0,
      PNG_COLOR_TYPE_GRAY, 8, p4_expect, sizeof p4_expect);
  convert_and_check (bin, dir, "p4-3x2", p4_3x2, sizeof p4_3x2, 0,
      PNG_COLOR_TYPE_GRAY, 8, p4_3x2_expect, sizeof p4_3x2_expect);
  convert_and_check (bin, dir, "p2-4bit", p2_4bit, strlen (p2_4bit), 0,
      PNG_COLOR_TYPE_GRAY, 8, p2_4bit_expect, sizeof p2_4bit_expect);
  convert_and_check (bin, dir, "p2-4bit-i", p2_4bit, strlen (p2_4bit), 1,
      PNG_COLOR_TYPE_GRAY, 8, p2_4bit_expect, sizeof p2_4bit_expect);
  convert_and_check (bin, dir, "p5-4bit", p5_4bit, sizeof p5_4bit, 0,
      PNG_COLOR_TYPE_GRAY, 8, p2_4bit_expect, sizeof p2_4bit_expect);
  convert_and_check (bin, dir, "p2-2bit", p2_2bit, strlen (p2_2bit), 0,
      PNG_COLOR_TYPE_GRAY, 8, p2_2bit_expect, sizeof p2_2bit_expect);
  convert_and_check (bin, dir, "p2-1bit", p2_1bit, strlen (p2_1bit), 0,
      PNG_COLOR_TYPE_GRAY, 8, p2_1bit_expect, sizeof p2_1bit_expect);
  convert_and_check (bin, dir, "p1", p1, strlen (p1), 0,
      PNG_COLOR_TYPE_GRAY, 8, p1_expect, sizeof p1_expect);
  convert_and_check (bin, dir, "p1-3", p1_3, strlen (p1_3), 0,
      PNG_COLOR_TYPE_GRAY, 8, p1_3_expect, sizeof p1_3_expect);
  convert_and_check (bin, dir, "p3", p3, strlen (p3), 0,
      PNG_COLOR_TYPE_RGB, 8, p3_expect, sizeof p3_expect);
  convert_and_check (bin, dir, "p6", p6, sizeof p6, 0,
      PNG_COLOR_TYPE_RGB, 8, p6_expect, sizeof p6_expect);
  convert_and_check (bin, dir, "p5-8", p5_8, sizeof p5_8, 0,
      PNG_COLOR_TYPE_GRAY, 8, p5_8_expect, sizeof p5_8_expect);
  convert_and_check (bin, dir, "p2-8", p2_8, strlen (p2_8), 0,
      PNG_COLOR_TYPE_GRAY, 8, p5_8_expect, sizeof p5_8_expect);
  convert_and_check (bin, dir, "p5-16", p5_16, sizeof p5_16, 0,
      PNG_COLOR_TYPE_GRAY, 16, p5_16_expect, sizeof p5_16_expect);
  convert_and_check (bin, dir, "p2-16", p2_16, strlen (p2_16), 0,
      PNG_COLOR_TYPE_GRAY, 16, p5_16_expect, sizeof p5_16_expect);

  if (snprintf (color_pnm, sizeof color_pnm, "%s/color.pnm", dir) < (int) sizeof color_pnm &&
      snprintf (alpha_pnm, sizeof alpha_pnm, "%s/alpha.pnm", dir) < (int) sizeof alpha_pnm &&
      snprintf (alpha_png, sizeof alpha_png, "%s/alpha.png", dir) < (int) sizeof alpha_png &&
      write_file (color_pnm, p2_alpha, strlen (p2_alpha)) == 0 &&
      write_file (alpha_pnm, alpha_pgm, strlen (alpha_pgm)) == 0)
  {
    pid_t pid = fork ();
    int status = 1;

    if (pid == 0)
    {
      execl (bin, bin, "-a", alpha_pnm, color_pnm, alpha_png, (char *) NULL);
      _exit (127);
    }
    if (pid > 0 && waitpid (pid, &status, 0) > 0 &&
        WIFEXITED (status) && WEXITSTATUS (status) == 0 &&
        read_samples (alpha_png, got, sizeof got, &got_n, &color_type, &bit_depth) == 0 &&
        color_type == PNG_COLOR_TYPE_GRAY_ALPHA && bit_depth == 8 &&
        got_n == sizeof alpha_expect &&
        memcmp (got, alpha_expect, sizeof alpha_expect) == 0)
      status = 0;
    else
      status = 1;

    check (status == 0, "gray-alpha-4bit");
  }
  else
    check (0, "gray-alpha-4bit");

  if (failures != 0)
  {
    fprintf (stderr, "%d pnm2png checks failed\n", failures);
    return 1;
  }

  printf ("pnm2png checks passed\n");
  return 0;
}
